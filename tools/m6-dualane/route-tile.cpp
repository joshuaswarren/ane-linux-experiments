#include "ggml.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <sys/ioctl.h>

namespace {
constexpr int tile = 256, hidden = 2048, outputs = 512;
using mul_mat_fn = decltype(&ggml_mul_mat_ext);

struct engine {
    int fd;
    uint64_t handle;
};

struct call_io {
    uint32_t version, flags;
    uint64_t handle;
    uint32_t in_id, out_id, in_len, out_len;
    uint64_t in_ptr, out_ptr, latency_ns, digest;
    uint32_t output_bytes, reserved;
};
static_assert(sizeof(call_io) == 72);

struct configuration {
    engine engines[2]{};
    int count = 0;
    bool enabled = false;

    configuration() {
        const char * setting = std::getenv("Q4_TILE_ANE");
        if (!setting) return;
        unsigned long long h0 = 0, h1 = 0;
        int fd0 = -1, fd1 = -1;
        char extra;
        int parsed = std::sscanf(setting, "%d:%llx,%d:%llx%c", &fd0, &h0, &fd1, &h1, &extra);
        GGML_ASSERT(parsed == 2 || parsed == 4);
        engines[0] = {fd0, h0};
        if (parsed == 4) engines[1] = {fd1, h1};
        count = parsed / 2;
        GGML_ASSERT(fd0 >= 3 && h0 && (count == 1 || (fd1 >= 3 && fd1 != fd0 && h1)));
        enabled = true;
    }
};

void execute_shard(ggml_tensor * dst, int shard, int nshards, const engine & eng) {
    const auto * input = dst->src[0];
    const int64_t lo = input->ne[1] * shard / nshards;
    const int64_t hi = input->ne[1] * (shard + 1) / nshards;
    ggml_fp16_t in[tile], out[tile];
    for (int64_t row = lo; row < hi; ++row) {
        auto * x = reinterpret_cast<const float *>(static_cast<const char *>(input->data) + row * input->nb[1]);
        ggml_fp32_to_fp16_row(x, in, tile);
        call_io call{1, 0, eng.handle, 5, 4, sizeof(in), sizeof(out),
                     reinterpret_cast<uintptr_t>(in), reinterpret_cast<uintptr_t>(out), 0, 0, 0, 0};
        if (ioctl(eng.fd, _IOWR('H', 1, call_io), &call) != 0) {
            std::perror("Q4_TILE_ANE ioctl");
            std::abort();
        }
        GGML_ASSERT(call.output_bytes == sizeof(out));
        auto * y = reinterpret_cast<float *>(static_cast<char *>(dst->data) + row * dst->nb[1]);
        ggml_fp16_to_fp32_row(out, y, tile);
        for (int col = 0; col < tile; ++col) GGML_ASSERT(std::isfinite(y[col]));
    }
    std::fprintf(stderr, "Q4_TILE_ANE engine=%d rows=%lld\n", shard, static_cast<long long>(hi - lo));
}

void execute_tile(ggml_tensor * dst, int ith, int nth, void * userdata) {
    const auto * config = static_cast<const configuration *>(userdata);
    for (int shard = ith; shard < config->count; shard += nth) {
        execute_shard(dst, shard, config->count, config->engines[shard]);
    }
}
}

extern "C" ggml_tensor * ggml_mul_mat_ext(ggml_context * ctx, ggml_tensor * w, ggml_tensor * x,
                                        ggml_tensor * a_scale, ggml_tensor * b_scale) {
    static const auto multiply = reinterpret_cast<mul_mat_fn>(dlsym(RTLD_NEXT, "ggml_mul_mat_ext"));
    static configuration config;
    GGML_ASSERT(multiply);
    if (!config.enabled || w->data == nullptr || x->ne[1] < 32 ||
        std::strcmp(ggml_get_name(w), "blk.0.ffn_gate_shexp.weight") != 0) {
        return multiply(ctx, w, x, a_scale, b_scale);
    }
    GGML_ASSERT(w->type == GGML_TYPE_Q8_0 && w->ne[0] == hidden && w->ne[1] == outputs);
    GGML_ASSERT(a_scale == nullptr && b_scale == nullptr);
    GGML_ASSERT(ggml_is_contiguous(w) && ggml_is_matrix(w) && ggml_is_matrix(x));
    GGML_ASSERT(x->type == GGML_TYPE_F32 && x->ne[0] == hidden && x->nb[0] == sizeof(float));
    const int64_t rows = x->ne[1];
    auto * x_head = ggml_view_2d(ctx, x, tile, rows, x->nb[1], 0);
    auto * x_tail = ggml_view_2d(ctx, x, hidden - tile, rows, x->nb[1], tile * x->nb[0]);
    auto * w_tail = ggml_view_2d(ctx, w, hidden - tile, tile, w->nb[1], ggml_row_size(w->type, tile));
    auto * w_bottom = ggml_view_2d(ctx, w, hidden, outputs - tile, w->nb[1], tile * w->nb[1]);
    auto * head = ggml_custom_4d(ctx, GGML_TYPE_F32, tile, rows, 1, 1, &x_head, 1, execute_tile, 2, &config);
    ggml_set_name(head, "q4_tile_ane");
    auto * top = ggml_add(ctx, head, multiply(ctx, w_tail, x_tail, nullptr, nullptr));
    return ggml_concat(ctx, top, multiply(ctx, w_bottom, x, nullptr, nullptr), 0);
}
