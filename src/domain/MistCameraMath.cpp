#include "domain/MistCameraMath.h"

#include <cmath>
#include <utility>

namespace SITD::Domain
{
  namespace
  {
    [[nodiscard]] std::array<float, 16> Transpose4x4(const std::array<float, 16>& m) noexcept
    {
      std::array<float, 16> out{};
      for (std::size_t r = 0; r < 4; ++r) {
        for (std::size_t c = 0; c < 4; ++c) {
          out[r * 4 + c] = m[c * 4 + r];
        }
      }
      return out;
    }

    [[nodiscard]] std::array<double, 4> MulRowMajorColVec(
      const std::array<float, 16>& m,
      double                       x,
      double                       y,
      double                       z,
      double                       w) noexcept
    {
      std::array<double, 4> out{};
      for (std::size_t r = 0; r < 4; ++r) {
        out[r] =
          static_cast<double>(m[r * 4 + 0]) * x +
          static_cast<double>(m[r * 4 + 1]) * y +
          static_cast<double>(m[r * 4 + 2]) * z +
          static_cast<double>(m[r * 4 + 3]) * w;
      }
      return out;
    }

    [[nodiscard]] bool InvertRowMajor4x4(
      const std::array<float, 16>& m,
      std::array<float, 16>&       outInv) noexcept
    {
      double aug[4][8]{};
      for (std::size_t r = 0; r < 4; ++r) {
        for (std::size_t c = 0; c < 4; ++c) {
          const double v = static_cast<double>(m[r * 4 + c]);
          if (!std::isfinite(v)) {
            return false;
          }
          aug[r][c]     = v;
          aug[r][c + 4] = (r == c) ? 1.0 : 0.0;
        }
      }

      for (std::size_t col = 0; col < 4; ++col) {
        std::size_t pivotRow = col;
        double      maxAbs   = std::fabs(aug[col][col]);
        for (std::size_t r = col + 1; r < 4; ++r) {
          const double cand = std::fabs(aug[r][col]);
          if (cand > maxAbs) {
            maxAbs   = cand;
            pivotRow = r;
          }
        }
        if (!std::isfinite(maxAbs) || maxAbs < 1e-12) {
          return false;
        }
        if (pivotRow != col) {
          for (std::size_t k = 0; k < 8; ++k) {
            std::swap(aug[col][k], aug[pivotRow][k]);
          }
        }

        const double invPivot = 1.0 / aug[col][col];
        for (std::size_t k = 0; k < 8; ++k) {
          aug[col][k] *= invPivot;
        }

        for (std::size_t r = 0; r < 4; ++r) {
          if (r == col) {
            continue;
          }
          const double factor = aug[r][col];
          if (factor == 0.0) {
            continue;
          }
          for (std::size_t k = 0; k < 8; ++k) {
            aug[r][k] -= factor * aug[col][k];
          }
        }
      }

      for (std::size_t r = 0; r < 4; ++r) {
        for (std::size_t c = 0; c < 4; ++c) {
          const double v = aug[r][c + 4];
          if (!std::isfinite(v)) {
            return false;
          }
          outInv[r * 4 + c] = static_cast<float>(v);
        }
      }
      return true;
    }

    struct OrientationEval
    {
      bool   ok{false};
      double xyError{1e9};
      double ndcZ{0.0};
    };

    [[nodiscard]] OrientationEval EvaluateOrientation(
      const std::array<float, 16>& rowMajorM,
      double                       fx,
      double                       fy,
      double                       fz) noexcept
    {
      constexpr double kProbeDist = 100.0;
      const auto       clip       = MulRowMajorColVec(rowMajorM, fx * kProbeDist, fy * kProbeDist, fz * kProbeDist, 1.0);
      if (!std::isfinite(clip[0]) || !std::isfinite(clip[1]) || !std::isfinite(clip[2]) || !std::isfinite(clip[3])) {
        return {};
      }
      if (clip[3] <= 1e-3) {
        return {};
      }
      const double ndcX  = clip[0] / clip[3];
      const double ndcY  = clip[1] / clip[3];
      const double ndcZ  = clip[2] / clip[3];
      const double xyErr = std::fabs(ndcX) + std::fabs(ndcY);

      OrientationEval res{};
      res.xyError = xyErr;
      res.ndcZ    = ndcZ;
      res.ok      = (xyErr < 0.5) && (ndcZ > 0.0) && (ndcZ < 1.0);
      return res;
    }
  }  // namespace

  MistCameraMatrixResult BuildValidatedRowMajorInvViewProj(
    const std::array<float, 16>& viewProjRaw,
    const Float4&                viewForward) noexcept
  {
    MistCameraMatrixResult result{};

    const double fLenSq =
      static_cast<double>(viewForward.x) * static_cast<double>(viewForward.x) +
      static_cast<double>(viewForward.y) * static_cast<double>(viewForward.y) +
      static_cast<double>(viewForward.z) * static_cast<double>(viewForward.z);
    if (!std::isfinite(fLenSq) || fLenSq < 1e-6) {
      return result;
    }
    const double invFLen = 1.0 / std::sqrt(fLenSq);
    const double fx      = static_cast<double>(viewForward.x) * invFLen;
    const double fy      = static_cast<double>(viewForward.y) * invFLen;
    const double fz      = static_cast<double>(viewForward.z) * invFLen;

    const auto transposed     = Transpose4x4(viewProjRaw);
    const auto evalDirect     = EvaluateOrientation(viewProjRaw, fx, fy, fz);
    const auto evalTransposed = EvaluateOrientation(transposed, fx, fy, fz);

    bool   useTransposed = false;
    double chosenNdcZ    = 0.9;
    if (evalDirect.ok && evalTransposed.ok) {
      useTransposed = evalTransposed.xyError < evalDirect.xyError;
      chosenNdcZ    = useTransposed ? evalTransposed.ndcZ : evalDirect.ndcZ;
    } else if (evalTransposed.ok) {
      useTransposed = true;
      chosenNdcZ    = evalTransposed.ndcZ;
    } else if (evalDirect.ok) {
      useTransposed = false;
      chosenNdcZ    = evalDirect.ndcZ;
    } else {
      return result;
    }

    const auto&           chosenMat = useTransposed ? transposed : viewProjRaw;
    std::array<float, 16> invMat{};
    if (!InvertRowMajor4x4(chosenMat, invMat)) {
      return result;
    }

    // Self-verify: unprojecting screen center (0, 0, chosenNdcZ, 1) must point along viewForward.
    const auto worldH = MulRowMajorColVec(invMat, 0.0, 0.0, chosenNdcZ, 1.0);
    if (!std::isfinite(worldH[3]) || std::fabs(worldH[3]) < 1e-8) {
      return result;
    }
    const double rx   = worldH[0] / worldH[3];
    const double ry   = worldH[1] / worldH[3];
    const double rz   = worldH[2] / worldH[3];
    const double rLen = std::sqrt(rx * rx + ry * ry + rz * rz);
    if (!std::isfinite(rLen) || rLen < 1e-4) {
      return result;
    }
    const double fwdDot = (rx * fx + ry * fy + rz * fz) / rLen;

    result.invViewProj     = invMat;
    result.transposedInput = useTransposed;
    result.forwardDot      = static_cast<float>(fwdDot);
    result.testNdcZ        = static_cast<float>(chosenNdcZ);
    result.valid           = fwdDot > 0.85;
    return result;
  }
}  // namespace SITD::Domain
