#import <Foundation/Foundation.h>

#include <cstdint>
#include <cstdio>
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <unistd.h>
#include <vector>

// H16 (subtype 7) and H17 (subtype 9) containers need normalisation for the
// Linux ane driver's load validator; H13/H14 output is already acceptable and
// the normaliser rejects every other subtype.
static bool targetNeedsNormalise(NSString *architecture, NSString *artifact) {
  NSString *arch = architecture.lowercaseString;
  if ([arch isEqualToString:@"h16"] || [arch isEqualToString:@"h17"]) return true;
  std::FILE *f = std::fopen(artifact.fileSystemRepresentation, "rb");
  if (!f) return false;
  uint8_t hdr[12];
  size_t n = std::fread(hdr, 1, sizeof(hdr), f);
  std::fclose(f);
  if (n != sizeof(hdr)) return false;
  const uint32_t subtype = uint32_t(hdr[8]) | uint32_t(hdr[9]) << 8 |
                           uint32_t(hdr[10]) << 16 | uint32_t(hdr[11]) << 24;
  return subtype == 7 || subtype == 9;
}

// Resolve the sibling hwx-normalise next to this binary; _NSGetExecutablePath
// keeps working when the tool is invoked through PATH (argv[0] has no dir).
static NSString *normaliserPath(void) {
  uint32_t size = 0;
  _NSGetExecutablePath(NULL, &size);
  std::vector<char> buf(size);
  if (_NSGetExecutablePath(buf.data(), &size) != 0) return nil;
  NSString *self = [NSString stringWithUTF8String:buf.data()];
  return [[self stringByDeletingLastPathComponent]
      stringByAppendingPathComponent:@"hwx-normalise"];
}

// Launch directly: no shell, so quotes or spaces in paths cannot inject.
static int runNormaliser(NSString *norm, NSString *artifact) {
  if (![[NSFileManager defaultManager] isExecutableFileAtPath:norm]) return 127;
  NSTask *task = [[NSTask alloc] init];
  task.launchPath = norm;
  task.arguments = @[artifact];
  [task launch];
  [task waitUntilExit];
  return task.terminationStatus;
}

typedef unsigned int ANECStatus;
typedef void (^ANECCompileCallback)(ANECStatus, NSDictionary *);
typedef int (*ANECCompileFn)(NSDictionary *, NSDictionary *,
                             ANECCompileCallback);

// On macOS 26+ ANECompiler.framework has no on-disk binary (dyld cache only),
// so ANECCompile is resolved at run time; dlopen finds it through the shared
// cache on every macOS version.
static ANECCompileFn anecCompile(void) {
  static ANECCompileFn fn;
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    void *handle = dlopen(
        "/System/Library/PrivateFrameworks/ANECompiler.framework/ANECompiler",
        RTLD_LAZY | RTLD_LOCAL);
    fn = handle ? (ANECCompileFn)dlsym(handle, "ANECCompile") : NULL;
  });
  return fn;
}

int main(int argc, char **argv) {
  @autoreleasepool {
    if (argc < 3 || argc > 4) {
      std::fprintf(stderr, "usage: %s CAPTURE_DIR OUTPUT_DIR [TARGET_ARCH]\n",
                   argv[0]);
      return 2;
    }

    NSFileManager *files = NSFileManager.defaultManager;
    NSString *capture = [[NSString stringWithUTF8String:argv[1]]
        stringByStandardizingPath];
    NSString *output = [[NSString stringWithUTF8String:argv[2]]
        stringByStandardizingPath];
    NSString *architecture = argc == 4
        ? [NSString stringWithUTF8String:argv[3]]
        : @"h13";
    NSString *mil = [capture stringByAppendingPathComponent:@"model.mil"];
    NSString *weights = [capture stringByAppendingPathComponent:@"weights.bin"];
    if (![files isReadableFileAtPath:mil] || ![files isReadableFileAtPath:weights]) {
      std::fprintf(stderr, "capture must contain readable model.mil and weights.bin\n");
      return 2;
    }
    NSError *directoryError = nil;
    if (![files createDirectoryAtPath:output
          withIntermediateDirectories:YES
                           attributes:nil
                                error:&directoryError]) {
      std::fprintf(stderr, "cannot create output directory: %s\n",
                   directoryError.localizedDescription.UTF8String);
      return 2;
    }
    if (![capture hasSuffix:@"/"]) capture = [capture stringByAppendingString:@"/"];
    if (![output hasSuffix:@"/"]) output = [output stringByAppendingString:@"/"];

    NSDictionary *network = @{
      @"NetworkSourceFileName": @"model.mil",
      @"NetworkSourcePath": capture,
    };
    NSDictionary *options = @{
      @"InputNetworks": @[network],
      @"OutputFilePath": output,
      @"OutputFileName": @"model.hwx",
    };
    NSDictionary *flags = @{
      @"TargetArchitecture": architecture,
    };

    ANECCompileFn compile = anecCompile();
    if (!compile) {
      std::fprintf(stderr, "cannot resolve ANECCompile via dlopen\n");
      return 2;
    }

    __block ANECStatus callbackStatus = 0;
    __block bool callbackCalled = false;
    int result = compile(options, flags,
        ^(ANECStatus status, NSDictionary *info) {
          callbackCalled = true;
          callbackStatus = status;
          std::fprintf(stderr, "callback_status=%u\n", status);
          // The info dictionary carries the only error detail (for example
          // ErrorList=InvalidMILProgram); the unified log adds nothing.
          if (status != 0 && info != nil) {
            std::fprintf(stderr, "callback_info=%s\n",
                         info.description.UTF8String);
          }
          std::fflush(stderr);
        });
    std::printf("ANECCompile=%d callback_status=%u\n", result, callbackStatus);
    std::fflush(stdout);
    if (result != 0 || (callbackCalled && callbackStatus != 0)) return 1;

    NSString *artifact = [output stringByAppendingPathComponent:@"model.hwx"];
    for (int attempt = 0; attempt < 600; ++attempt) {
      NSDictionary *attributes = [files attributesOfItemAtPath:artifact error:nil];
      if ([attributes fileSize] > 0) {
        // Normalise ANECCompile's container for the Linux ane driver
        // (tools/hwx_normalise.cpp). The raw compiler output is refused by
        // the driver's load validator; a normalised file must pass
        // tools/hwx_check.py. Fail loudly rather than emit a refused file.
        // H13/H14 targets skip this: their containers need no rewrite.
        if (targetNeedsNormalise(architecture, artifact)) {
          NSString *norm = normaliserPath();
          int rc = norm ? runNormaliser(norm, artifact) : 127;
          if (rc != 0) {
            std::fprintf(stderr,
                "hwx-normalise failed (rc=%d); output kept unnormalised\n", rc);
            return 1;
          }
        }
        return 0;
      }
      usleep(100000);
    }
    std::fprintf(stderr, "compiler did not create model.hwx within 60 seconds\n");
    return 1;
  }
}
