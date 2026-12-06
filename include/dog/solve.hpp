#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <vector>
#include "dog/dual.hpp"

namespace dog {

struct MapElitesConfig {
    uint32_t bins_x = 24;
    uint32_t bins_y = 20;
    uint32_t init_samples = 1024;
    uint32_t evaluations = 60000;
    uint64_t seed = 0xD06F01D5ULL;
    double min_x = 0.0;
    double max_x = 1.0;
    double min_y = 0.0;
    double max_y = 1.0;
};

struct EvalResult {
    double bx = 0.0;
    double by = 0.0;
    double fitness = 0.0;
    uint64_t checksum = 0;
};

template <typename Genotype>
struct ArchiveCell {
    bool occupied = false;
    Genotype genotype{};
    EvalResult eval{};
};

template <typename Genotype>
struct MapElitesResult {
    std::vector<ArchiveCell<Genotype>> grid;
    uint32_t bins_x = 0;
    uint32_t bins_y = 0;
    uint32_t filled = 0;
    double qd_score = 0.0;
    uint64_t evals = 0;
    double wall_ms = 0.0;
    uint64_t checksum_acc = 0;
};

namespace detail {

inline uint64_t xorshift64star(uint64_t& s) noexcept {
    if (s == 0ULL) {
        s = 0x9e3779b97f4a7c15ULL;
    }
    s ^= s >> 12;
    s ^= s << 25;
    s ^= s >> 27;
    return s * 0x2545F4914F6CDD1DULL;
}

} // namespace detail

template <typename Genotype, typename SampleFn, typename MutateFn, typename EvalFn>
MapElitesResult<Genotype> run_map_elites(
    const MapElitesConfig& cfg,
    SampleFn&& sample,
    MutateFn&& mutate,
    EvalFn&& eval
) {
    const auto t0 = std::chrono::steady_clock::now();

    MapElitesResult<Genotype> res;
    res.bins_x = std::max(1u, cfg.bins_x);
    res.bins_y = std::max(1u, cfg.bins_y);
    res.grid.resize(static_cast<std::size_t>(res.bins_x) * res.bins_y);

    std::vector<uint32_t> occupied;
    occupied.reserve(res.grid.size());

    uint64_t rng = cfg.seed;

    auto insert = [&](const Genotype& g, const EvalResult& r) {
        res.checksum_acc = res.checksum_acc * 1315423911ULL + r.checksum + 1ULL;
        ++res.evals;

        const double nx = (cfg.max_x > cfg.min_x)
            ? (r.bx - cfg.min_x) / (cfg.max_x - cfg.min_x)
            : 0.0;
        const double ny = (cfg.max_y > cfg.min_y)
            ? (r.by - cfg.min_y) / (cfg.max_y - cfg.min_y)
            : 0.0;

        const int64_t ix = static_cast<int64_t>(std::floor(nx * static_cast<double>(res.bins_x)));
        const int64_t iy = static_cast<int64_t>(std::floor(ny * static_cast<double>(res.bins_y)));
        const uint32_t bx = static_cast<uint32_t>(
            std::clamp<int64_t>(ix, 0, static_cast<int64_t>(res.bins_x) - 1));
        const uint32_t by = static_cast<uint32_t>(
            std::clamp<int64_t>(iy, 0, static_cast<int64_t>(res.bins_y) - 1));
        const uint32_t idx = by * res.bins_x + bx;

        auto& cell = res.grid[idx];
        if (!cell.occupied) {
            cell.occupied = true;
            cell.genotype = g;
            cell.eval = r;
            occupied.push_back(idx);
            ++res.filled;
        } else if (r.fitness > cell.eval.fitness) {
            cell.genotype = g;
            cell.eval = r;
        }
    };

    const uint32_t init_n = std::min(cfg.init_samples, cfg.evaluations);
    for (uint32_t i = 0; i < init_n; ++i) {
        Genotype g = sample(rng);
        insert(g, eval(g));
    }

    for (uint32_t i = init_n; i < cfg.evaluations; ++i) {
        if (occupied.empty()) {
            Genotype g = sample(rng);
            insert(g, eval(g));
        } else {
            const uint32_t parent_idx = occupied[detail::xorshift64star(rng) % occupied.size()];
            Genotype child = mutate(res.grid[parent_idx].genotype, rng);
            insert(child, eval(child));
        }
    }

    double qd = 0.0;
    for (uint32_t idx : occupied) {
        qd += res.grid[idx].eval.fitness;
    }
    res.qd_score = qd;

    const auto t1 = std::chrono::steady_clock::now();
    res.wall_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return res;
}

struct AdamConfig {
    double lr = 0.05;
    double beta1 = 0.9;
    double beta2 = 0.999;
    double eps = 1e-8;
    double tol_loss = 1e-12;
    double tol_grad = 1e-9;
    uint32_t max_iters = 500;
};

template <int K>
struct AdamResult {
    std::array<double, K> params{};
    double final_loss = 0.0;
    uint32_t iters = 0;
    double wall_ms = 0.0;
};

template <int K, typename LossGradFn>
AdamResult<K> adam_solve(
    std::array<double, K> init,
    const std::array<double, K>& lo,
    const std::array<double, K>& hi,
    LossGradFn&& eval_fn,
    const AdamConfig& cfg = {}
) {
    static_assert(K > 0, "adam_solve requires K > 0");
    const auto t0 = std::chrono::steady_clock::now();

    std::array<double, K> p = init;
    for (int i = 0; i < K; ++i) {
        const auto idx = static_cast<std::size_t>(i);
        p[idx] = std::clamp(p[idx], lo[idx], hi[idx]);
    }
    std::array<double, K> m{};
    std::array<double, K> v{};

    double best_loss = 1e300;
    std::array<double, K> best_p = p;
    uint32_t used_iters = 0;

    constexpr double kPi = 3.14159265358979323846;

    for (uint32_t iter = 1; iter <= cfg.max_iters; ++iter) {
        used_iters = iter;

        Dual<K> loss;
        if constexpr (std::invocable<LossGradFn&, const std::array<Dual<K>, K>&>) {
            std::array<Dual<K>, K> dparams;
            for (int i = 0; i < K; ++i) {
                dparams[static_cast<std::size_t>(i)] = Dual<K>::var(
                    p[static_cast<std::size_t>(i)], i);
            }
            loss = eval_fn(dparams);
        } else {
            loss = eval_fn(p);
        }

        if (loss.val < best_loss) {
            best_loss = loss.val;
            best_p = p;
        }

        double grad_sq = 0.0;
        for (int i = 0; i < K; ++i) {
            const double g = loss.grad[static_cast<std::size_t>(i)];
            grad_sq += g * g;
        }
        const double grad_norm = std::sqrt(grad_sq);
        if (loss.val <= cfg.tol_loss || grad_norm <= cfg.tol_grad) {
            break;
        }

        const double decay = 0.5 * (1.0 + std::cos(
            kPi * static_cast<double>(iter) / static_cast<double>(cfg.max_iters)));
        const double lr_t = cfg.lr * (0.05 + 0.95 * decay);

        const double b1_corr = 1.0 - std::pow(cfg.beta1, static_cast<double>(iter));
        const double b2_corr = 1.0 - std::pow(cfg.beta2, static_cast<double>(iter));

        for (int i = 0; i < K; ++i) {
            const auto idx = static_cast<std::size_t>(i);
            const double g = std::clamp(loss.grad[idx], -100.0, 100.0);
            m[idx] = cfg.beta1 * m[idx] + (1.0 - cfg.beta1) * g;
            v[idx] = cfg.beta2 * v[idx] + (1.0 - cfg.beta2) * g * g;
            const double m_hat = m[idx] / b1_corr;
            const double v_hat = v[idx] / b2_corr;
            p[idx] -= lr_t * m_hat / (std::sqrt(v_hat) + cfg.eps);
            p[idx] = std::clamp(p[idx], lo[idx], hi[idx]);
        }
    }

    const auto t1 = std::chrono::steady_clock::now();
    const double wall_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return AdamResult<K>{best_p, best_loss, used_iters, wall_ms};
}

} // namespace dog
