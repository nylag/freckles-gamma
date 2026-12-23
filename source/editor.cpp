#include "editor.h"

#include "plugin/controller.h"
#include "sky_physics.h"

#include "vstgui/lib/coffscreencontext.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

namespace Steinberg {
namespace Vst {

using namespace VSTGUI;
using namespace freckulator;

namespace frkui {

namespace {

constexpr int kCanvasW = 1320;
constexpr int kCanvasH = 850;
constexpr float kPiF = 3.14159265358979323846f;

// ---- Palette ----
const CColor kBg(13, 17, 25);
const CColor kPanel(22, 28, 39);
const CColor kText(235, 231, 220);
const CColor kDim(129, 139, 156);
const CColor kDimDark(86, 96, 114);
const CColor kAmber(255, 177, 84);
const CColor kAmberLight(255, 214, 150);
const CColor kTeal(94, 210, 197);
const CColor kTealLight(156, 230, 220);
const CColor kClipRed(255, 86, 64);

// ---- Geometry ----
constexpr float kCountX = 424.f, kCountY = 55.f;
constexpr float kScatterX = 510.f, kScatterY = 55.f;
constexpr float kDelayX = 596.f, kDelayY = 55.f;
constexpr float kFeedbackX = 682.f, kFeedbackY = 55.f;
constexpr float kCrossX = 768.f, kCrossY = 55.f;
constexpr float kBigArcR = 31.f, kBigBodyR = 22.f, kBigHitR = 36.f;

constexpr float kToggleW = 102.f, kToggleH = 20.f;
constexpr float kSyncPillX = 26.f, kSyncPillY = 60.f;
constexpr float kPingPillX = 134.f, kPingPillY = 60.f;
constexpr float kRandomizeX = 26.f, kRandomizeY = 86.f;
constexpr float kRandomizeW = 210.f, kRandomizeH = 22.f;

constexpr float kDryWetX = 890.f, kDryWetY = 54.f;
constexpr float kGateX = 978.f, kGateY = 54.f;
constexpr float kSmallArcR = 20.f, kSmallBodyR = 14.f, kSmallHitR = 26.f;

constexpr float kSkyL = 16.f, kSkyT = 128.f, kSkyR = 1304.f, kSkyB = 240.f;

constexpr float kBoardX = 16.f, kBoardY = 250.f;
constexpr float kCardW = 248.f, kCardH = 140.f;
constexpr float kColPitch = 256.f, kRowPitch = 149.f;
constexpr float kBoardW = 3.f * kColPitch + kCardW;
constexpr float kBoardH = 3.f * kRowPitch + kCardH;
constexpr float kKnobPitchX = 46.4f;
constexpr float kKnobRow1Y = 41.f, kKnobRow2Y = 96.f;
constexpr float kPanKnobX = 205.f, kPanKnobY = 13.f;

constexpr float kStripX = 1044.f, kStripY = 250.f, kStripW = 260.f, kStripH = 587.f;
constexpr float kFaderX = kStripX + 198.f;
constexpr float kFaderTop = kStripY + 164.f;
constexpr float kFaderBottom = kStripY + 556.f;

// ---- Fonts ----
const SharedPointer<CFontDesc> kFTitle = VSTGUI::makeOwned<CFontDesc>("Segoe UI", 26, kBoldFace);
const SharedPointer<CFontDesc> kFSub = VSTGUI::makeOwned<CFontDesc>("Segoe UI", 8.5, kBoldFace);
const SharedPointer<CFontDesc> kFSection = VSTGUI::makeOwned<CFontDesc>("Segoe UI", 9.5, kBoldFace);
const SharedPointer<CFontDesc> kFCardTitle = VSTGUI::makeOwned<CFontDesc>("Segoe UI", 10.5, kBoldFace);
const SharedPointer<CFontDesc> kFLabel = VSTGUI::makeOwned<CFontDesc>("Segoe UI", 7.5);
const SharedPointer<CFontDesc> kFLabelBold = VSTGUI::makeOwned<CFontDesc>("Segoe UI", 7.5, kBoldFace);
const SharedPointer<CFontDesc> kFValue = VSTGUI::makeOwned<CFontDesc>("Segoe UI", 8.5, kBoldFace);
const SharedPointer<CFontDesc> kFBigValue = VSTGUI::makeOwned<CFontDesc>("Segoe UI", 17, kBoldFace);
const SharedPointer<CFontDesc> kFBigValueSmall = VSTGUI::makeOwned<CFontDesc>("Segoe UI", 10, kBoldFace);
const SharedPointer<CFontDesc> kFTiny = VSTGUI::makeOwned<CFontDesc>("Segoe UI", 7, kBoldFace);
const SharedPointer<CFontDesc> kFTooltip = VSTGUI::makeOwned<CFontDesc>("Segoe UI", 9.5, kBoldFace);
const SharedPointer<CFontDesc> kFTempo = VSTGUI::makeOwned<CFontDesc>("Segoe UI", 17, kBoldFace);
const SharedPointer<CFontDesc> kFActiveCount = VSTGUI::makeOwned<CFontDesc>("Segoe UI", 12, kBoldFace);
const SharedPointer<CFontDesc> kFVUScale = VSTGUI::makeOwned<CFontDesc>("Segoe UI", 6.5, kBoldFace);
const SharedPointer<CFontDesc> kFStatus = VSTGUI::makeOwned<CFontDesc>("Segoe UI", 8.5, kBoldFace);
const SharedPointer<CFontDesc> kFReadout = VSTGUI::makeOwned<CFontDesc>("Consolas", 9, kBoldFace);

CColor alpha(const CColor& c, uint8_t a) { return CColor(c.red, c.green, c.blue, a); }

CColor mixColor(const CColor& a, const CColor& b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    auto mix = [t](uint8_t x, uint8_t y) {
        return static_cast<uint8_t>(std::lround(static_cast<float>(x) +
                                               (static_cast<float>(y) -
                                                static_cast<float>(x)) * t));
    };
    return CColor(mix(a.red, b.red), mix(a.green, b.green), mix(a.blue, b.blue),
                  mix(a.alpha, b.alpha));
}

void fillRoundRect(CDrawContext* c, const CRect& r, CCoord radius, const CColor& fill) {
    CGraphicsPath* path = c->createRoundRectGraphicsPath(r, radius);
    if (!path) {
        c->setFillColor(fill);
        c->drawRect(r, kDrawFilled);
        return;
    }
    c->setFillColor(fill);
    c->drawGraphicsPath(path, CDrawContext::kPathFilled);
    path->forget();
}

void strokeRoundRect(CDrawContext* c, const CRect& r, CCoord radius, const CColor& stroke,
                     CCoord width) {
    CGraphicsPath* path = c->createRoundRectGraphicsPath(r, radius);
    c->setFrameColor(stroke);
    c->setLineWidth(width);
    if (!path) {
        c->drawRect(r, kDrawStroked);
        return;
    }
    c->drawGraphicsPath(path, CDrawContext::kPathStroked);
    path->forget();
}

void text(CDrawContext* c, const CFontRef& font, const CColor& color, const std::string& s,
          const CRect& r, CHoriTxtAlign align = kLeftText) {
    if (s.empty()) return;
    c->setFont(font);
    c->setFontColor(color);
    c->drawString(s.c_str(), r, align);
}

void arc(CDrawContext* c, float cx, float cy, float radius, float a0Deg, float a1Deg,
         const CColor& color, float width) {
    if (a1Deg <= a0Deg) return;
    c->setFrameColor(color);
    c->setLineWidth(width);
    c->drawArc(CRect(cx - radius, cy - radius, cx + radius, cy + radius),
               static_cast<double>(a0Deg), static_cast<double>(a1Deg), kDrawStroked);
}

void fillCircle(CDrawContext* c, float cx, float cy, float radius, const CColor& color) {
    c->setFillColor(color);
    c->drawEllipse(CRect(cx - radius, cy - radius, cx + radius, cy + radius), kDrawFilled);
}

CPoint vuPoint(float pivotX, float pivotY, float radius, float degreesFromUp) {
    const float a = degreesFromUp * kPiF / 180.f;
    return CPoint(pivotX + radius * std::sin(a), pivotY - radius * std::cos(a));
}

std::string formatOneDecimal(float v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f", v);
    return std::string(buf);
}

} // namespace

class FreckulatorView : public CView {
public:
    FreckulatorView(const CRect& size, FreckulatorController* controller)
    : CView(size), ctrl_(controller) {
        std::random_device rd;
        const auto now = static_cast<uint32_t>(
            std::chrono::high_resolution_clock::now().time_since_epoch().count());
        rng_.seed(rd() ^ now);
        starAmp_.fill(0.0f);
        vuNeedle_[0] = vuNeedle_[1] = -80.0f;
        makeBackgroundStars();
        regenerateSky();
        // Place the cursor off-canvas so the first frame has no hover state.
        mouse_ = CPoint(-1000, -1000);
    }

    CLASS_METHODS_NOCOPY(FreckulatorView, CView)

    void tick() {
        // The idle timer runs at 30 Hz; derive smoothing from the real step so
        // the ballistics keep their time constants.
        constexpr float dt = 1.0f / 30.0f;
        elapsed_ += dt;
        if (elapsed_ > 100000.0f) elapsed_ = 0.0f;
        if (ctrl_) {
            const float ampCoef = 1.0f - std::exp(-dt / 0.036f);
            const float sideCoef = 1.0f - std::exp(-dt / 0.055f);
            for (int i = 0; i < kNumFreckles; ++i) {
                const float target = ctrl_->laneMeter(i);
                starAmp_[static_cast<size_t>(i)] +=
                    (target - starAmp_[static_cast<size_t>(i)]) * ampCoef;
                const float side = ctrl_->laneSide(i);
                starSide_[static_cast<size_t>(i)] +=
                    (side - starSide_[static_cast<size_t>(i)]) * sideCoef;
                starFlash_[static_cast<size_t>(i)] =
                    std::max(0.0f, starFlash_[static_cast<size_t>(i)] - dt / 0.15f);
            }
            updateSky(dt);
            const float vuCoef = 1.0f - std::exp(-dt / 0.033f);
            const float tl = std::clamp(ctrl_->meterVuL(), -20.0f, 9.0f);
            const float tr = std::clamp(ctrl_->meterVuR(), -20.0f, 9.0f);
            vuNeedle_[0] += (tl - vuNeedle_[0]) * vuCoef;
            vuNeedle_[1] += (tr - vuNeedle_[1]) * vuCoef;
        }
        if (randomizeHeld_) {
            randomizeAccum_ += dt;
            if (randomizeAccum_ >= 0.14f) {
                randomizeAccum_ = 0.0f;
                randomizeFilters();
            }
        }
        randomizeFlash_ = std::max(0.0f, randomizeFlash_ - dt / 0.18f);
        invalid();
    }

    // Freckles drift toward louder ones and fall into slow orbits as they
    // gather. Loudness comes from the same perceptual dB mapping as the glow.
    void updateSky(float dt) {
        if (!ctrl_) return;
        const int count = countNow();
        if (count < 2) return;

        const bool pingPong = norm(kPingPong) >= 0.5f;
        const float scatter = static_cast<float>(std::clamp(
            normalizedToPlain(kScatter, static_cast<double>(norm(kScatter))) / 100.0,
            0.0, 1.0));

        float mass[kNumFreckles] = {};
        float maxLit = 0.0f;
        for (int i = 0; i < count; ++i) {
            const float amp = starAmp_[static_cast<size_t>(i)];
            const float db = amp > 1e-5f ? 20.0f * std::log10(amp) : -100.0f;
            const float lit = std::clamp((db + 54.0f) / 54.0f, 0.0f, 1.0f);
            mass[i] = std::max(0.05f, lit);
            maxLit = std::max(maxLit, lit);
        }
        // All silent: keep the field still (idle shimmer is a draw-time effect).
        if (maxLit < 1e-4f) {
            for (auto& s : stars_) s.boost = std::max(0.0f, s.boost - dt * 2.0f);
            return;
        }

        float ax[kNumFreckles] = {};
        float ay[kNumFreckles] = {};
        constexpr float kGravity = 650.0f;
        constexpr float kGravityRange = 220.0f;
        constexpr float kOrbitRadius = 46.0f;
        constexpr float kMinSep = 13.0f;
        for (int i = 0; i < count; ++i) {
            for (int j = i + 1; j < count; ++j) {
                const float dx = stars_[static_cast<size_t>(j)].x -
                                 stars_[static_cast<size_t>(i)].x;
                const float dy = stars_[static_cast<size_t>(j)].y -
                                 stars_[static_cast<size_t>(i)].y;
                const float d2 = std::max(1.0f, dx * dx + dy * dy);
                const float d = std::sqrt(d2);
                const float nx = dx / d;
                const float ny = dy / d;

                // Mutual gravity: a louder star pulls its neighbours harder.
                // The reach fades to zero so distant stars are not captured.
                const float reach = std::clamp(1.0f - d / kGravityRange, 0.0f, 1.0f);
                const float pull = kGravity * reach * reach / std::max(d, 24.0f);
                ax[i] += nx * pull * mass[j];
                ay[i] += ny * pull * mass[j];
                ax[j] -= nx * pull * mass[i];
                ay[j] -= ny * pull * mass[i];

                // Tangential swirl near a cluster turns collapse into orbit.
                if (d < kOrbitRadius) {
                    const float t = 1.0f - d / kOrbitRadius;
                    const float swirl =
                        55.0f * t * (mass[i] + mass[j]) * (pingPong ? 0.6f : 1.0f);
                    ax[i] += -ny * swirl;
                    ay[i] += nx * swirl;
                    ax[j] += ny * swirl;
                    ay[j] += -nx * swirl;
                }

                // Short-range spacing keeps the orbit from degenerating.
                // Ping-pong mode hands close range over to hard collisions.
                if (!pingPong && d < kMinSep) {
                    const float push = (kMinSep - d) / kMinSep * 520.0f;
                    ax[i] -= nx * push;
                    ay[i] -= ny * push;
                    ax[j] += nx * push;
                    ay[j] += ny * push;
                }
            }
        }

        // Stereo sway: each freckle is pushed toward the channel its lane is
        // currently coming out of, so the field swings with the ping-pong.
        if (pingPong) {
            for (int i = 0; i < count; ++i) {
                const float side = starSide_[static_cast<size_t>(i)];
                const float weight = std::min(1.0f, std::abs(side) * 1.5f);
                ax[i] += side * weight * 1000.0f * mass[i];
            }
        }

        const float baseDamping = std::exp(-3.6f * dt);
        const float boostDamping = std::exp(-1.0f * dt);
        for (int i = 0; i < count; ++i) {
            Star& s = stars_[static_cast<size_t>(i)];
            const float damping = s.boost > 0.0f ? boostDamping : baseDamping;
            s.vx = (s.vx + ax[i] * dt) * damping;
            s.vy = (s.vy + ay[i] * dt) * damping;
            const float maxSpeed = 38.0f + (pingPong ? 32.0f : 0.0f) + 82.0f * s.boost;
            const float speed = std::sqrt(s.vx * s.vx + s.vy * s.vy);
            if (speed > maxSpeed) {
                s.vx *= maxSpeed / speed;
                s.vy *= maxSpeed / speed;
            }
            if (pingPong) s.vx = std::clamp(s.vx, -70.0f, 70.0f);
            s.x += s.vx * dt;
            s.y += s.vy * dt;
            const float minX = kSkyL + 30.0f, maxX = kSkyR - 30.0f;
            const float minY = kSkyT + 28.0f, maxY = kSkyB - 14.0f;
            if (s.x < minX) { s.x = minX; s.vx = std::abs(s.vx) * 0.4f; }
            if (s.x > maxX) { s.x = maxX; s.vx = -std::abs(s.vx) * 0.4f; }
            if (s.y < minY) { s.y = minY; s.vy = std::abs(s.vy) * 0.4f; }
            if (s.y > maxY) { s.y = maxY; s.vy = -std::abs(s.vy) * 0.4f; }
        }

        // Horizontal placement mirrors the live stereo field for every lane
        // with signal; silent lanes hold their position.
        {
            const float minX = kSkyL + 30.0f, maxX = kSkyR - 30.0f;
            const float follow = 1.0f - std::exp(-dt / 0.04f);
            for (int i = 0; i < count; ++i) {
                Star& s = stars_[static_cast<size_t>(i)];
                if (starAmp_[static_cast<size_t>(i)] <= 1e-4f) continue;
                const float target =
                    skyStereoX(starSide_[static_cast<size_t>(i)], minX, maxX);
                s.x += (target - s.x) * follow;
                s.vx *= 0.5f;
            }
        }

        if (!pingPong) return;

        // Elastic star-to-star bounces, harder as Scatter rises. The launch
        // kick keeps them fast until they escape each other's gravity.
        float impact[kNumFreckles] = {};
        const float restitution = 0.55f + 0.40f * scatter;
        const float launchSpeed = 70.0f + 40.0f * scatter;
        resolveSkyCollisions(stars_.data(), mass, impact, count, 7.0f, restitution,
                             launchSpeed);
        for (int i = 0; i < count; ++i) {
            Star& s = stars_[static_cast<size_t>(i)];
            const float speed = std::sqrt(s.vx * s.vx + s.vy * s.vy);
            constexpr float kMaxBoostSpeed = 120.0f;
            if (speed > kMaxBoostSpeed) {
                s.vx *= kMaxBoostSpeed / speed;
                s.vy *= kMaxBoostSpeed / speed;
            }
            s.x = std::clamp(s.x, kSkyL + 30.0f, kSkyR - 30.0f);
            s.y = std::clamp(s.y, kSkyT + 28.0f, kSkyB - 14.0f);
            if (impact[i] > 0.0f) {
                starFlash_[static_cast<size_t>(i)] =
                    std::min(1.0f, starFlash_[static_cast<size_t>(i)] + impact[i] * 0.6f);
            }
            // Keep the boost while still inside the gravity well, drop it fast
            // once the star has broken away.
            float nearest = 1e9f;
            for (int j = 0; j < count; ++j) {
                if (j == i) continue;
                const float dx = stars_[static_cast<size_t>(j)].x - s.x;
                const float dy = stars_[static_cast<size_t>(j)].y - s.y;
                nearest = std::min(nearest, std::sqrt(dx * dx + dy * dy));
            }
            const float decay = nearest > 90.0f ? 4.0f : 0.6f;
            s.boost = std::max(0.0f, s.boost - decay * dt);
        }
    }

    // ---------------------------------------------------------------- events

    void onMouseDownEvent(MouseDownEvent& event) override {
        mouse_ = event.mousePosition;
        mouseInside_ = true;
        if (!ctrl_) return;

        if (event.buttonState.isRight()) {
            const Hit h = hitTest(mouse_);
            if (h.kind == HitKind::Knob || h.kind == HitKind::Toggle) {
                resetParam(h.param);
                event.consumed = true;
            } else if (h.kind == HitKind::Fader) {
                resetParam(kOutputLevel);
                event.consumed = true;
            }
            updateHover();
            invalid();
            return;
        }
        if (!event.buttonState.isLeft()) return;

        const Hit h = hitTest(mouse_);
        switch (h.kind) {
            case HitKind::Knob:
                if (event.clickCount >= 2) {
                    resetParam(h.param);
                } else {
                    dragParam_ = h.param;
                    dragStartY_ = mouse_.y;
                    dragStartNorm_ = norm(dragParam_);
                    ctrl_->beginEdit(dragParam_);
                }
                event.consumed = true;
                break;
            case HitKind::Toggle: {
                oneShot(h.param, norm(h.param) >= 0.5f ? 0.0f : 1.0f);
                event.consumed = true;
                break;
            }
            case HitKind::Randomize:
                randomizeHeld_ = true;
                randomizeAccum_ = 0.0f;
                randomizeFilters();
                regenerateSky();
                event.consumed = true;
                break;
            case HitKind::Fader:
                if (event.clickCount >= 2) {
                    resetParam(kOutputLevel);
                } else {
                    faderDrag_ = true;
                    faderStartNorm_ = norm(kOutputLevel);
                    ctrl_->beginEdit(kOutputLevel);
                    setFaderFromY(mouse_.y);
                }
                event.consumed = true;
                break;
            case HitKind::Sky:
                if (event.clickCount >= 2) {
                    regenerateSky();
                    event.consumed = true;
                }
                break;
            default:
                break;
        }
        updateHover();
        invalid();
    }

    void onMouseMoveEvent(MouseMoveEvent& event) override {
        mouse_ = event.mousePosition;
        mouseInside_ = true;
        if (!ctrl_) return;

        if (dragParam_ >= 0) {
            const float sensitivity = event.modifiers.is(ModifierKey::Shift) ? 1150.0f : 190.0f;
            const float delta =
                static_cast<float>(dragStartY_ - mouse_.y) / sensitivity;
            applyParam(dragParam_, dragStartNorm_ + delta);
            event.consumed = true;
        } else if (faderDrag_) {
            setFaderFromY(mouse_.y);
            event.consumed = true;
        }
        updateHover();
        invalid();
    }

    void onMouseUpEvent(MouseUpEvent& event) override {
        mouse_ = event.mousePosition;
        bool wasActive = false;
        if (dragParam_ >= 0) {
            if (ctrl_) ctrl_->endEdit(dragParam_);
            dragParam_ = -1;
            wasActive = true;
        }
        if (faderDrag_) {
            if (ctrl_) ctrl_->endEdit(kOutputLevel);
            faderDrag_ = false;
            wasActive = true;
        }
        if (randomizeHeld_) {
            randomizeHeld_ = false;
            wasActive = true;
        }
        if (wasActive) event.consumed = true;
        updateHover();
        invalid();
    }

    void onMouseCancelEvent(MouseCancelEvent& event) override {
        bool wasActive = false;
        if (dragParam_ >= 0) {
            if (ctrl_) {
                ctrl_->setParamNormalized(dragParam_, dragStartNorm_);
                ctrl_->performEdit(dragParam_, dragStartNorm_);
                ctrl_->endEdit(dragParam_);
            }
            dragParam_ = -1;
            wasActive = true;
        }
        if (faderDrag_) {
            if (ctrl_) {
                ctrl_->setParamNormalized(kOutputLevel, faderStartNorm_);
                ctrl_->performEdit(kOutputLevel, faderStartNorm_);
                ctrl_->endEdit(kOutputLevel);
            }
            faderDrag_ = false;
            wasActive = true;
        }
        if (randomizeHeld_) {
            randomizeHeld_ = false;
            wasActive = true;
        }
        if (wasActive) event.consumed = true;
        invalid();
    }

    void onMouseWheelEvent(MouseWheelEvent& event) override {
        mouse_ = event.mousePosition;
        mouseInside_ = true;
        if (!ctrl_) return;
        const Hit h = hitTest(mouse_);
        ParamID pid = -1;
        if (h.kind == HitKind::Knob || h.kind == HitKind::Toggle) pid = h.param;
        else if (h.kind == HitKind::Fader) pid = kOutputLevel;
        if (pid < 0) return;

        const int steps = paramSpec(pid).steps;
        float delta = 0.0f;
        if (steps > 1) {
            const float dir = event.deltaY > 0.0 ? 1.0f : (event.deltaY < 0.0 ? -1.0f : 0.0f);
            delta = dir / static_cast<float>(steps - 1);
        } else {
            const float fine = event.modifiers.is(ModifierKey::Shift) ? 0.18f : 1.0f;
            delta = static_cast<float>(event.deltaY) * 0.03f * fine;
        }
        if (delta != 0.0f) oneShot(pid, norm(pid) + delta);
        event.consumed = true;
        updateHover();
        invalid();
    }

    void onMouseEnterEvent(MouseEnterEvent& event) override {
        mouse_ = event.mousePosition;
        mouseInside_ = true;
        updateHover();
        invalid();
    }

    void onMouseExitEvent(MouseExitEvent& /*event*/) override {
        mouseInside_ = false;
        randomizeHeld_ = false;
        if (dragParam_ < 0 && !faderDrag_) {
            hover_ = Hit{};
            hoverStarLane_ = -1;
            hoverLane_ = -1;
        }
        invalid();
    }

    // ------------------------------------------------------------------ draw

    void draw(CDrawContext* context) override {
        setDirty(false);
        if (!ctrl_) {
            context->setFillColor(kBg);
            context->drawRect(getViewSize(), kDrawFilled);
            return;
        }
        drawBackground(context);
        drawHeader(context);
        drawSkyBackground(context);
        drawSkyStars(context);
        if (ensureBoardCache()) {
            context->drawBitmap(
                boardCache_.get(),
                CRect(kBoardX, kBoardY, kBoardX + kBoardW, kBoardY + kBoardH));
        } else {
            drawCards(context);
        }
        drawStrip(context);

        if (mouseInside_ && dragParam_ < 0 && !faderDrag_) {
            const std::string tip = tooltipText();
            if (!tip.empty()) drawTooltip(context, tip, mouse_.x, mouse_.y);
        }
    }

private:
    enum class HitKind { None, Knob, Toggle, Randomize, Fader, Sky, Card };
    struct Hit {
        HitKind kind = HitKind::None;
        int param = -1;
        int lane = -1;
    };
    using Star = SkyStar;
    struct BgStar {
        float x = 0.0f;
        float y = 0.0f;
        float r = 0.0f;
        uint8_t a = 40;
    };

    // --------------------------------------------------------------- helpers

    float norm(ParamID id) const {
        return static_cast<float>(ctrl_->getParamNormalized(id));
    }

    int countNow() const {
        const double plain = normalizedToPlain(kCount, norm(kCount));
        return std::clamp(static_cast<int>(std::lround(plain)), 1, kNumFreckles);
    }

    float snapValue(ParamID id, float value) const {
        value = std::clamp(value, 0.0f, 1.0f);
        const int steps = paramSpec(id).steps;
        if (steps > 1) {
            const float denom = static_cast<float>(steps - 1);
            value = std::round(value * denom) / denom;
        }
        return std::clamp(value, 0.0f, 1.0f);
    }

    void applyParam(ParamID id, float value) {
        const float v = snapValue(id, value);
        if (std::abs(norm(id) - v) < 1e-7f) return;
        ctrl_->setParamNormalized(id, v);
        ctrl_->performEdit(id, v);
    }

    void oneShot(ParamID id, float value) {
        const float v = snapValue(id, value);
        ctrl_->beginEdit(id);
        ctrl_->setParamNormalized(id, v);
        ctrl_->performEdit(id, v);
        ctrl_->endEdit(id);
    }

    void resetParam(ParamID id) {
        const double def = plainToNormalized(id, paramSpec(id).defaultValue);
        oneShot(id, static_cast<float>(def));
    }

    // Re-rolls the filter section of every active Freckle. Held repeats are
    // driven from tick().
    void randomizeFilters() {
        if (!ctrl_) return;
        std::uniform_real_distribution<float> u(0.0f, 1.0f);
        auto logRange = [&](float lo, float hi) {
            return static_cast<double>(lo * std::pow(hi / lo, u(rng_)));
        };
        auto setLanePlain = [&](int lane, int kind, double plain) {
            const ParamID id = laneParamId(lane, kind);
            oneShot(id, static_cast<float>(plainToNormalized(id, plain)));
        };
        const int count = countNow();
        for (int lane = 0; lane < count; ++lane) {
            setLanePlain(lane, kLaneCutoff, logRange(80.0f, 14000.0f));
            setLanePlain(lane, kLaneResonance, 65.0 * static_cast<double>(u(rng_)));
            setLanePlain(lane, kLaneEnvAmount, -3.0 + 8.0 * static_cast<double>(u(rng_)));
            setLanePlain(lane, kLaneAttack, logRange(1.0f, 80.0f));
            setLanePlain(lane, kLaneDecay, logRange(50.0f, 800.0f));
            setLanePlain(lane, kLaneSustain, 20.0 + 70.0 * static_cast<double>(u(rng_)));
            setLanePlain(lane, kLaneRelease, logRange(100.0f, 1200.0f));
        }
        randomizeFlash_ = 1.0f;
    }

    void setFaderFromY(CCoord y) {
        float t = std::clamp(
            static_cast<float>((kFaderBottom - y) / (kFaderBottom - kFaderTop)), 0.0f,
            1.0f);
        // Gentle 0 dB detent so unity gain is easy to land on.
        const float zeroNorm =
            static_cast<float>(plainToNormalized(kOutputLevel, 0.0));
        if (std::abs(t - zeroNorm) < 0.012f) t = zeroNorm;
        applyParam(kOutputLevel, t);
    }

    Hit hitTest(const CPoint& p) const {
        Hit h;
        const float x = static_cast<float>(p.x);
        const float y = static_cast<float>(p.y);
        auto hitCircle = [&](float cx, float cy, float r) {
            const float dx = x - cx;
            const float dy = y - cy;
            return dx * dx + dy * dy <= r * r;
        };
        if (hitCircle(kCountX, kCountY, kBigHitR)) {
            h.kind = HitKind::Knob;
            h.param = kCount;
            return h;
        }
        if (hitCircle(kScatterX, kScatterY, kBigHitR)) {
            h.kind = HitKind::Knob;
            h.param = kScatter;
            return h;
        }
        if (hitCircle(kDelayX, kDelayY, kBigHitR)) {
            h.kind = HitKind::Knob;
            h.param = kDelayMacro;
            return h;
        }
        if (hitCircle(kFeedbackX, kFeedbackY, kBigHitR)) {
            h.kind = HitKind::Knob;
            h.param = kFeedbackMacro;
            return h;
        }
        if (hitCircle(kCrossX, kCrossY, kBigHitR)) {
            h.kind = HitKind::Knob;
            h.param = kPingPongCross;
            return h;
        }
        auto hitRect = [&](float rx, float ry, float rw, float rh) {
            return x >= rx && x <= rx + rw && y >= ry && y <= ry + rh;
        };
        if (hitRect(kSyncPillX, kSyncPillY, kToggleW, kToggleH)) {
            h.kind = HitKind::Toggle;
            h.param = kMasterSync;
            return h;
        }
        if (hitRect(kPingPillX, kPingPillY, kToggleW, kToggleH)) {
            h.kind = HitKind::Toggle;
            h.param = kPingPong;
            return h;
        }
        if (hitRect(kRandomizeX, kRandomizeY, kRandomizeW, kRandomizeH)) {
            h.kind = HitKind::Randomize;
            return h;
        }
        if (hitCircle(kDryWetX, kDryWetY, kSmallHitR)) {
            h.kind = HitKind::Knob;
            h.param = kDryWet;
            return h;
        }
        if (hitCircle(kGateX, kGateY, kSmallHitR)) {
            h.kind = HitKind::Knob;
            h.param = kGateThreshold;
            return h;
        }

        static const int kRevParams[4] = {kReverbMix, kReverbSize, kReverbDamping,
                                          kReverbPreDelay};
        for (int j = 0; j < 4; ++j) {
            const float cx = kStripX + 35.0f + j * 63.0f;
            const float cy = kStripY + 64.0f;
            if (hitCircle(cx, cy, 23.0f)) {
                h.kind = HitKind::Knob;
                h.param = kRevParams[j];
                return h;
            }
        }

        if (x >= kFaderX - 26.0f && x <= kFaderX + 30.0f && y >= kFaderTop - 14.0f &&
            y <= kFaderBottom + 14.0f) {
            h.kind = HitKind::Fader;
            h.param = kOutputLevel;
            return h;
        }

        for (int lane = 0; lane < kNumFreckles; ++lane) {
            const int row = lane / 4;
            const int col = lane % 4;
            const float x0 = kBoardX + col * kColPitch;
            const float y0 = kBoardY + row * kRowPitch;
            if (x < x0 || x > x0 + kCardW || y < y0 || y > y0 + kCardH) continue;

            const CRect panArea(x0 + 193.0f, y0 + 1.0f, x0 + 217.0f, y0 + 25.0f);
            if (panArea.pointInside(p)) {
                h.kind = HitKind::Knob;
                h.param = laneParamId(lane, kLanePan);
                h.lane = lane;
                return h;
            }
            const bool synced = norm(kMasterSync) >= 0.5f;
            static const int kRow1Kinds[5] = {kLaneTime, kLaneFeedback, kLaneVolume,
                                              kLaneCutoff, kLaneResonance};
            static const int kRow2Kinds[5] = {kLaneAttack, kLaneDecay, kLaneSustain,
                                              kLaneRelease, kLaneEnvAmount};
            for (int rowK = 0; rowK < 2; ++rowK) {
                for (int colK = 0; colK < 5; ++colK) {
                    const float kcx = x0 + 31.2f + colK * kKnobPitchX;
                    const float kcy = y0 + (rowK == 0 ? kKnobRow1Y : kKnobRow2Y);
                    if (!hitCircle(kcx, kcy, 18.5f)) continue;
                    int kind = rowK == 0 ? kRow1Kinds[colK] : kRow2Kinds[colK];
                    if (kind == kLaneTime && synced) kind = kLaneDivision;
                    h.kind = HitKind::Knob;
                    h.param = laneParamId(lane, kind);
                    h.lane = lane;
                    return h;
                }
            }
            h.kind = HitKind::Card;
            h.lane = lane;
            return h;
        }

        if (x >= kSkyL && x <= kSkyR && y >= kSkyT && y <= kSkyB) {
            h.kind = HitKind::Sky;
        }
        return h;
    }

    void updateHover() {
        if (!ctrl_) return;
        hover_ = hitTest(mouse_);
        hoverStarLane_ = -1;
        if (mouse_.x >= kSkyL && mouse_.x <= kSkyR && mouse_.y >= kSkyT &&
            mouse_.y <= kSkyB) {
            float best = 20.0f * 20.0f;
            for (int i = 0; i < kNumFreckles; ++i) {
                const float dx = static_cast<float>(mouse_.x) - stars_[static_cast<size_t>(i)].x;
                const float dy = static_cast<float>(mouse_.y) - stars_[static_cast<size_t>(i)].y;
                const float d2 = dx * dx + dy * dy;
                if (d2 <= best) {
                    best = d2;
                    hoverStarLane_ = i;
                }
            }
        }
        if (hoverStarLane_ >= 0) {
            hoverLane_ = hoverStarLane_;
        } else if (hover_.kind != HitKind::None && hover_.lane >= 0) {
            hoverLane_ = hover_.lane;
        } else {
            hoverLane_ = -1;
        }
    }

    void makeBackgroundStars() {
        bgStars_.clear();
        std::uniform_real_distribution<float> ux(kSkyL + 18.0f, kSkyR - 18.0f);
        std::uniform_real_distribution<float> uy(kSkyT + 26.0f, kSkyB - 8.0f);
        std::uniform_real_distribution<float> ur(0.5f, 1.15f);
        std::uniform_int_distribution<int> ua(16, 54);
        bgStars_.reserve(60);
        for (int i = 0; i < 60; ++i) {
            BgStar b;
            b.x = ux(rng_);
            b.y = uy(rng_);
            b.r = ur(rng_);
            b.a = static_cast<uint8_t>(ua(rng_));
            bgStars_.push_back(b);
        }
    }

    void regenerateSky() {
        std::uniform_real_distribution<float> ux(kSkyL + 44.0f, kSkyR - 44.0f);
        std::uniform_real_distribution<float> uy(kSkyT + 34.0f, kSkyB - 14.0f);
        for (int i = 0; i < kNumFreckles; ++i) {
            Star best{ux(rng_), uy(rng_)};
            float bestMinD2 = -1.0f;
            for (int attempt = 0; attempt < 800; ++attempt) {
                const float x = ux(rng_);
                const float y = uy(rng_);
                float minD2 = 1e12f;
                for (int j = 0; j < i; ++j) {
                    const float dx = x - stars_[static_cast<size_t>(j)].x;
                    const float dy = y - stars_[static_cast<size_t>(j)].y;
                    minD2 = std::min(minD2, dx * dx + dy * dy);
                }
                if (minD2 > bestMinD2) {
                    bestMinD2 = minD2;
                    best = Star{x, y};
                }
                if (minD2 >= 62.0f * 62.0f) break;
            }
            stars_[static_cast<size_t>(i)] = best;
        }
        hoverStarLane_ = -1;
        hoverLane_ = -1;
        invalid();
    }

    std::string tooltipText() const {
        if (hoverStarLane_ >= 0) {
            char buf[96];
            const float amp = ctrl_->laneMeter(hoverStarLane_);
            if (amp <= 1e-5f) {
                std::snprintf(buf, sizeof(buf), "FRECKLE %02d  \xE2\x80\x94  SILENT",
                              hoverStarLane_ + 1);
            } else {
                std::snprintf(buf, sizeof(buf), "FRECKLE %02d  \xE2\x80\x94  %.1f dB",
                              hoverStarLane_ + 1, 20.0f * std::log10(amp));
            }
            return std::string(buf);
        }
        if (hover_.kind == HitKind::Knob || hover_.kind == HitKind::Toggle) {
            const ParamID id = hover_.param;
            const std::string name = paramName(id);
            const double plain =
                normalizedToPlain(id, static_cast<double>(norm(id)));
            std::string value = formatParamValue(id, plain);
            const auto& spec = paramSpec(id);
            if (spec.lane >= 0 && spec.laneKind == kLaneDivision &&
                norm(kMasterSync) >= 0.5f) {
                const double macro =
                    normalizedToPlain(kDelayMacro, norm(kDelayMacro));
                value = divisionName(
                    effectiveDivision(static_cast<int>(std::lround(plain)), macro));
            }
            return name + "   " + value;
        }
        if (hover_.kind == HitKind::Randomize) {
            return "Randomize ladder filters (hold to repeat)";
        }
        if (hover_.kind == HitKind::Fader) {
            return "Output Level   " +
                   formatParamValue(kOutputLevel,
                                    normalizedToPlain(kOutputLevel, norm(kOutputLevel)));
        }
        return {};
    }

    // --------------------------------------------------------------- drawing

    void drawBackground(CDrawContext* c) {
        c->setFillColor(kBg);
        c->drawRect(getViewSize(), kDrawFilled);
        // Soft top band behind the header controls.
        c->setFillColor(CColor(16, 21, 30));
        c->drawRect(CRect(0, 0, kCanvasW, 122), kDrawFilled);
        c->setFillColor(CColor(24, 31, 43));
        c->drawRect(CRect(0, 121, kCanvasW, 122), kDrawFilled);
    }

    void drawKnob(CDrawContext* c, float cx, float cy, float arcR, float bodyR, float value,
                  bool active, const CColor& accent, bool hovered, bool large, float lineW) {
        const float n = std::clamp(value, 0.0f, 1.0f);
        const float startDeg = 135.0f;
        const float sweepDeg = 270.0f;
        const CColor trackCol = active ? CColor(38, 47, 62) : CColor(28, 35, 46);
        arc(c, cx, cy, arcR, startDeg, startDeg + sweepDeg, trackCol, lineW);
        if (n > 0.002f) {
            const CColor arcCol =
                active ? (hovered ? kAmberLight : accent)
                       : (hovered ? CColor(130, 114, 88) : CColor(78, 86, 100));
            arc(c, cx, cy, arcR, startDeg, startDeg + sweepDeg * n, arcCol, lineW);
        }

        const CColor body =
            active ? (hovered ? CColor(40, 50, 66) : CColor(28, 35, 48))
                   : (hovered ? CColor(28, 35, 47) : CColor(21, 27, 37));
        fillCircle(c, cx, cy, bodyR, body);
        const CColor rim = hovered ? (active ? kAmberLight : CColor(170, 140, 98))
                                   : (active ? CColor(72, 86, 106) : CColor(41, 49, 63));
        c->setFrameColor(rim);
        c->setLineWidth(large ? 1.8f : 1.2f);
        c->drawEllipse(CRect(cx - bodyR + 0.6f, cy - bodyR + 0.6f, cx + bodyR - 0.6f,
                             cy + bodyR - 0.6f),
                       kDrawStroked);

        const float a = (startDeg + sweepDeg * n) * kPiF / 180.0f;
        const float ca = std::cos(a);
        const float sa = std::sin(a);
        const float r0 = bodyR * 0.26f;
        const float r1 = bodyR * 0.84f;
        const CColor ptrCol = active ? (hovered ? kAmberLight : kText)
                                     : (hovered ? CColor(190, 184, 168) : CColor(92, 101, 116));
        c->setFrameColor(ptrCol);
        c->setLineWidth(large ? 2.4f : 1.7f);
        c->drawLine(CPoint(cx + ca * r0, cy + sa * r0), CPoint(cx + ca * r1, cy + sa * r1));
        const float pr = large ? 2.3f : 1.4f;
        fillCircle(c, cx + ca * r1, cy + sa * r1, pr,
                   active ? (hovered ? kAmberLight : accent) : CColor(72, 80, 94));
    }

    void drawToggle(CDrawContext* c, float x, float y, ParamID id, const char* label,
                    const CColor& accent) {
        const bool on = norm(id) >= 0.5f;
        const bool hov = hover_.kind == HitKind::Toggle && hover_.param == id;
        const CRect r(x, y, x + kToggleW, y + kToggleH);
        fillRoundRect(c, r, kToggleH * 0.5f, on ? alpha(accent, 46) : CColor(24, 31, 43));
        strokeRoundRect(c, r, kToggleH * 0.5f,
                        on ? accent : (hov ? kText : CColor(48, 60, 78)), 1.1f);
        if (on) fillCircle(c, x + 12.0f, y + kToggleH * 0.5f, 6.2f, alpha(accent, 55));
        fillCircle(c, x + 12.0f, y + kToggleH * 0.5f, 3.8f,
                   on ? accent : CColor(52, 62, 78));
        text(c, kFTiny, on ? kText : (hov ? kText : kDim), label,
             CRect(x + 21, y + 3, x + kToggleW - 6, y + kToggleH - 3), kLeftText);
    }

    void drawRandomizeButton(CDrawContext* c) {
        const bool hov = hover_.kind == HitKind::Randomize;
        const float flash = std::clamp(randomizeFlash_, 0.0f, 1.0f);
        const CRect r(kRandomizeX, kRandomizeY, kRandomizeX + kRandomizeW,
                      kRandomizeY + kRandomizeH);
        fillRoundRect(c, r, 5, hov ? CColor(38, 48, 64) : CColor(24, 31, 43));
        strokeRoundRect(c, r, 5,
                        flash > 0.02f ? kAmberLight : (hov ? kAmber : CColor(48, 60, 78)),
                        1.1f);
        text(c, kFTiny, flash > 0.02f ? kAmberLight : (hov ? kText : kDim),
             "RANDOMIZE FILTERS", r, kCenterText);
    }

    void drawHeader(CDrawContext* c) {
        // ---- Brand block
        text(c, kFTitle, kText, "FRECKLES GAMMA", CRect(24, 2, 334, 40), kLeftText);
        c->setFillColor(kAmber);
        c->drawRect(CRect(26, 40, 68, 42), kDrawFilled);
        text(c, kFSub, CColor(200, 172, 128),
             "SIXTEEN-LANE FILTERED DELAY FIELD",
             CRect(26, 44, 336, 56), kLeftText);
        drawToggle(c, kSyncPillX, kSyncPillY, kMasterSync, "MASTER SYNC", kTeal);
        drawToggle(c, kPingPillX, kPingPillY, kPingPong, "PING-PONG", kAmber);
        drawRandomizeButton(c);

        // ---- Center panel with the five big knobs
        fillRoundRect(c, CRect(342, 8, 848, 118), 10, CColor(16, 21, 30));
        strokeRoundRect(c, CRect(342, 8, 848, 118), 10, CColor(33, 43, 58), 1.0f);

        const int count = countNow();
        const bool countHover = hover_.kind == HitKind::Knob && hover_.param == kCount;
        for (int i = 0; i < 16; ++i) {
            const float a = (135.0f + 270.0f * static_cast<float>(i) / 15.0f) * kPiF / 180.0f;
            const float ca = std::cos(a);
            const float sa = std::sin(a);
            c->setFrameColor(i < count ? kAmber : CColor(50, 60, 78));
            c->setLineWidth(i < count ? 2.2f : 1.2f);
            c->drawLine(CPoint(kCountX + ca * 33.0f, kCountY + sa * 33.0f),
                        CPoint(kCountX + ca * 36.5f, kCountY + sa * 36.5f));
        }
        drawKnob(c, kCountX, kCountY, kBigArcR, kBigBodyR, norm(kCount), true, kAmber,
                 countHover, true, 4.0f);
        text(c, kFBigValue, countHover ? kAmberLight : CColor(255, 228, 186),
             std::to_string(count),
             CRect(kCountX - 26, kCountY - 13, kCountX + 26, kCountY + 13), kCenterText);
        text(c, kFLabelBold, countHover ? kAmberLight : CColor(198, 170, 128), "FRECKLES",
             CRect(kCountX - 42, 100, kCountX + 42, 113), kCenterText);

        const float scN = norm(kScatter);
        const bool scHover = hover_.kind == HitKind::Knob && hover_.param == kScatter;
        for (int i = 0; i <= 10; ++i) {
            const float a = (135.0f + 270.0f * static_cast<float>(i) / 10.0f) * kPiF / 180.0f;
            const float ca = std::cos(a);
            const float sa = std::sin(a);
            const bool on = static_cast<float>(i) <= scN * 10.0f + 0.001f;
            c->setFrameColor(on ? kTeal : CColor(46, 58, 74));
            c->setLineWidth(on ? 2.0f : 1.2f);
            c->drawLine(CPoint(kScatterX + ca * 33.0f, kScatterY + sa * 33.0f),
                        CPoint(kScatterX + ca * 36.0f, kScatterY + sa * 36.0f));
        }
        drawKnob(c, kScatterX, kScatterY, kBigArcR, kBigBodyR, scN, true, kTeal, scHover,
                 true, 4.0f);
        const double scPlain = normalizedToPlain(kScatter, static_cast<double>(scN));
        if (scPlain <= 0.05) {
            text(c, kFBigValueSmall, scHover ? kTealLight : kDim, "OFF",
                 CRect(kScatterX - 26, kScatterY - 10, kScatterX + 26, kScatterY + 10),
                 kCenterText);
        } else {
            text(c, kFBigValueSmall, scHover ? kTealLight : CColor(206, 244, 238),
                 formatParamValue(kScatter, scPlain),
                 CRect(kScatterX - 26, kScatterY - 10, kScatterX + 26, kScatterY + 10),
                 kCenterText);
        }
        text(c, kFLabelBold, scHover ? kTealLight : CColor(128, 180, 174), "SCATTER",
             CRect(kScatterX - 42, 100, kScatterX + 42, 113), kCenterText);

        // ---- Delay macro
        const float dlN = norm(kDelayMacro);
        const bool dlHover = hover_.kind == HitKind::Knob && hover_.param == kDelayMacro;
        drawKnob(c, kDelayX, kDelayY, kBigArcR, kBigBodyR, dlN, true, kTeal, dlHover, true,
                 4.0f);
        text(c, kFBigValueSmall, dlHover ? kTealLight : CColor(206, 244, 238),
             formatParamValue(kDelayMacro,
                              normalizedToPlain(kDelayMacro, static_cast<double>(dlN))),
             CRect(kDelayX - 30, kDelayY - 10, kDelayX + 30, kDelayY + 10), kCenterText);
        text(c, kFLabelBold, dlHover ? kTealLight : CColor(128, 180, 174), "DELAY",
             CRect(kDelayX - 42, 100, kDelayX + 42, 113), kCenterText);

        // ---- Feedback macro
        const float fmN = norm(kFeedbackMacro);
        const bool fmHover =
            hover_.kind == HitKind::Knob && hover_.param == kFeedbackMacro;
        drawKnob(c, kFeedbackX, kFeedbackY, kBigArcR, kBigBodyR, fmN, true, kAmber, fmHover,
                 true, 4.0f);
        text(c, kFBigValueSmall, fmHover ? kAmberLight : CColor(240, 214, 170),
             formatParamValue(
                 kFeedbackMacro,
                 normalizedToPlain(kFeedbackMacro, static_cast<double>(fmN))),
             CRect(kFeedbackX - 30, kFeedbackY - 10, kFeedbackX + 30, kFeedbackY + 10),
             kCenterText);
        text(c, kFLabelBold, fmHover ? kAmberLight : CColor(198, 170, 128), "FEEDBACK",
             CRect(kFeedbackX - 42, 100, kFeedbackX + 42, 113), kCenterText);

        // ---- Ping-pong cross-modulation (FREXXXLES)
        const float crN = norm(kPingPongCross);
        const bool crHover =
            hover_.kind == HitKind::Knob && hover_.param == kPingPongCross;
        drawKnob(c, kCrossX, kCrossY, kBigArcR, kBigBodyR, crN, true, kTeal, crHover,
                 true, 4.0f);
        text(c, kFBigValueSmall, crHover ? kTealLight : CColor(206, 244, 238),
             formatParamValue(kPingPongCross,
                              normalizedToPlain(kPingPongCross, static_cast<double>(crN))),
             CRect(kCrossX - 26, kCrossY - 10, kCrossX + 26, kCrossY + 10), kCenterText);
        text(c, kFLabelBold, crHover ? kTealLight : CColor(128, 180, 174), "X FRECKS X",
             CRect(kCrossX - 42, 100, kCrossX + 42, 113), kCenterText);

        // ---- Right cluster: Dry/Wet, Gate threshold, tempo and gate status
        fillRoundRect(c, CRect(850, 8, 1304, 118), 10, CColor(16, 21, 30));
        strokeRoundRect(c, CRect(850, 8, 1304, 118), 10, CColor(33, 43, 58), 1.0f);

        const bool dwHover = hover_.kind == HitKind::Knob && hover_.param == kDryWet;
        drawKnob(c, kDryWetX, kDryWetY, kSmallArcR, kSmallBodyR, norm(kDryWet), true, kAmber,
                 dwHover, false, 3.2f);
        text(c, kFLabelBold, dwHover ? kAmberLight : kDim, "DRY / WET",
             CRect(kDryWetX - 40, 19, kDryWetX + 40, 30), kCenterText);
        text(c, kFValue, dwHover ? kAmberLight : kText,
             formatParamValue(kDryWet, normalizedToPlain(kDryWet, norm(kDryWet))),
             CRect(kDryWetX - 38, 76, kDryWetX + 38, 90), kCenterText);

        const bool gtHover = hover_.kind == HitKind::Knob && hover_.param == kGateThreshold;
        drawKnob(c, kGateX, kGateY, kSmallArcR, kSmallBodyR, norm(kGateThreshold), true,
                 kAmber, gtHover, false, 3.2f);
        text(c, kFLabelBold, gtHover ? kAmberLight : kDim, "GATE THRESH",
             CRect(kGateX - 40, 19, kGateX + 40, 30), kCenterText);
        text(c, kFValue, gtHover ? kAmberLight : kText,
             formatParamValue(kGateThreshold,
                              normalizedToPlain(kGateThreshold, norm(kGateThreshold))),
             CRect(kGateX - 40, 76, kGateX + 40, 90), kCenterText);

        c->setFrameColor(CColor(35, 45, 60));
        c->setLineWidth(1.0f);
        c->drawLine(CPoint(1028, 18), CPoint(1028, 108));

        text(c, kFTiny, kDim, "HOST TEMPO", CRect(1040, 18, 1150, 29), kLeftText);
        char tempoBuf[32];
        const float bpm = ctrl_->meterTempo();
        std::snprintf(tempoBuf, sizeof(tempoBuf), "%.1f BPM", bpm > 0.0f ? bpm : 120.0f);
        text(c, kFTempo, kText, tempoBuf, CRect(1040, 29, 1180, 54), kLeftText);

        text(c, kFTiny, kDim, "ACTIVE", CRect(1186, 20, 1260, 31), kLeftText);
        char activeBuf[24];
        std::snprintf(activeBuf, sizeof(activeBuf), "%02d / 16", count);
        text(c, kFActiveCount, kAmberLight, activeBuf, CRect(1186, 32, 1270, 52), kLeftText);

        const bool audioGateOn = ctrl_->meterAudioGate();
        const bool midiGateOn = ctrl_->meterMidiGate();
        const float ledX = 1047.0f;
        fillCircle(c, ledX, 71.0f, 4.0f, audioGateOn ? kTeal : CColor(34, 44, 58));
        if (audioGateOn) fillCircle(c, ledX, 71.0f, 6.5f, alpha(kTeal, 50));
        text(c, kFLabel, kDim, "AUDIO GATE", CRect(1060, 64, 1160, 78), kLeftText);
        text(c, kFLabelBold, audioGateOn ? kTealLight : kDimDark,
             audioGateOn ? "OPEN" : "CLOSED", CRect(1150, 64, 1292, 78), kRightText);

        fillCircle(c, ledX, 93.0f, 4.0f, midiGateOn ? kAmber : CColor(44, 42, 42));
        if (midiGateOn) fillCircle(c, ledX, 93.0f, 6.5f, alpha(kAmber, 50));
        text(c, kFLabel, kDim, "MIDI GATE", CRect(1060, 86, 1160, 100), kLeftText);
        text(c, kFLabelBold, midiGateOn ? kAmberLight : kDimDark,
             midiGateOn ? "HELD" : "IDLE", CRect(1150, 86, 1292, 100), kRightText);
    }

    void drawStar(CDrawContext* c, int lane) {
        const Star& s = stars_[static_cast<size_t>(lane)];
        const int count = countNow();
        const bool active = lane < count;
        const bool hovered = lane == hoverLane_;
        if (!active) {
            fillCircle(c, s.x, s.y, 1.6f, CColor(58, 68, 88, 210));
            return;
        }
        const float amp =
            std::max(starAmp_[static_cast<size_t>(lane)], ctrl_->laneMeter(lane));
        const float db = amp > 1e-5f ? 20.0f * std::log10(amp) : -100.0f;
        const float lit = std::clamp((db + 54.0f) / 54.0f, 0.0f, 1.0f);
        const float glow = std::pow(lit, 1.35f);
        const float idle = 0.5f + 0.5f * std::sin(elapsed_ * 1.9f + lane * 1.73f);
        const float twinkle = 0.5f + 0.5f * std::sin(elapsed_ * 3.3f + lane * 2.17f);
        const float flash =
            std::clamp(starFlash_[static_cast<size_t>(lane)], 0.0f, 1.0f);

        // Cool palette: deep blue at rest, ice and cyan as the pulse grows.
        const CColor haloCol = mixColor(CColor(46, 92, 210), CColor(120, 220, 255), glow);
        const CColor sparkCol =
            mixColor(CColor(120, 190, 255), CColor(235, 250, 255), glow);

        // Halo: stacked translucent discs for a soft glow.
        const float haloR = 6.0f + 19.0f * glow + 1.4f * idle + 9.0f * flash;
        for (int k = 0; k < 4; ++k) {
            const float rr = haloR * (1.0f - 0.22f * static_cast<float>(k));
            const float a = std::min(255.0f, (6.0f + 24.0f * glow + 4.0f * idle +
                                              30.0f * flash) *
                                                (1.0f + 0.28f * static_cast<float>(k)));
            fillCircle(c, s.x, s.y, rr, alpha(haloCol, static_cast<uint8_t>(a)));
        }
        if (hovered) {
            c->setFrameColor(CColor(190, 226, 255, 210));
            c->setLineWidth(1.4f);
            const float rr = 15.0f + 6.0f * glow;
            c->drawEllipse(CRect(s.x - rr, s.y - rr, s.x + rr, s.y + rr), kDrawStroked);
        }
        const float coreR = 2.4f + 4.6f * glow + 0.3f * idle;
        fillCircle(c, s.x, s.y, coreR, sparkCol);
        fillCircle(c, s.x, s.y, std::max(1.0f, coreR * 0.45f),
                   CColor(245, 252, 255, static_cast<uint8_t>(170.0f + 70.0f * glow)));

        // Diffraction spikes, twinkling with time and pulse.
        const float tw = 0.75f + 0.35f * twinkle;
        const float len = coreR * (1.7f + 1.3f * glow) * tw;
        const uint8_t ga = static_cast<uint8_t>(45.0f + 110.0f * glow);
        c->setFrameColor(alpha(sparkCol, ga));
        c->setLineWidth(1.0f);
        c->drawLine(CPoint(s.x - len, s.y), CPoint(s.x + len, s.y));
        c->drawLine(CPoint(s.x, s.y - len), CPoint(s.x, s.y + len));
        if (glow > 0.65f) {
            const float dlen = len * 0.55f;
            const uint8_t da = static_cast<uint8_t>(25.0f + 70.0f * glow);
            c->setFrameColor(alpha(sparkCol, da));
            c->drawLine(CPoint(s.x - dlen, s.y - dlen), CPoint(s.x + dlen, s.y + dlen));
            c->drawLine(CPoint(s.x - dlen, s.y + dlen), CPoint(s.x + dlen, s.y - dlen));
        }
        if (flash > 0.01f) {
            const float rr = 9.0f + 16.0f * (1.0f - flash);
            c->setFrameColor(CColor(190, 232, 255, static_cast<uint8_t>(150.0f * flash)));
            c->setLineWidth(1.2f);
            c->drawEllipse(CRect(s.x - rr, s.y - rr, s.x + rr, s.y + rr), kDrawStroked);
        }
    }

    // Re-renders the 16-card board into a bitmap only when a parameter, the
    // active count or the hover state changed. Idle frames just blit it.
    bool ensureBoardCache() {
        if (!ctrl_) return false;
        const int count = countNow();
        const int hoverKind = static_cast<int>(hover_.kind);
        bool dirty = !boardCache_ || count != boardCount_ || hoverKind != boardHoverKind_ ||
                     hover_.param != boardHoverParam_ || hover_.lane != boardHoverLane_;
        for (int id = 0; id < kNumParams && !dirty; ++id) {
            if (ctrl_->getParamNormalized(id) != boardSnapshot_[static_cast<size_t>(id)]) {
                dirty = true;
            }
        }
        if (!dirty) return true;

        const double scale = getFrame() ? getFrame()->getScaleFactor() : 1.0;
        auto offscreen = COffscreenContext::create(CPoint(kBoardW, kBoardH), scale);
        if (!offscreen) return boardCache_ != nullptr;
        offscreen->beginDraw();
        CGraphicsTransform transform;
        transform.translate(-kBoardX, -kBoardY);
        {
            CDrawContext::Transform translation(*offscreen, transform);
            drawCards(offscreen.get());
        }
        offscreen->endDraw();

        boardCache_ = offscreen->getBitmap();
        for (int id = 0; id < kNumParams; ++id) {
            boardSnapshot_[static_cast<size_t>(id)] = ctrl_->getParamNormalized(id);
        }
        boardCount_ = count;
        boardHoverKind_ = hoverKind;
        boardHoverParam_ = hover_.param;
        boardHoverLane_ = hover_.lane;
        return boardCache_ != nullptr;
    }

    void drawSkyBackground(CDrawContext* c) {
        const CRect sky(kSkyL, kSkyT, kSkyR, kSkyB);
        fillRoundRect(c, sky, 10, CColor(9, 13, 21));
        strokeRoundRect(c, sky, 10, CColor(33, 43, 59), 1.0f);

        for (const auto& b : bgStars_) {
            fillCircle(c, b.x, b.y, b.r, CColor(170, 190, 220, b.a));
        }
        text(c, kFSection, CColor(118, 190, 182), "FRECKLE FIELD",
             CRect(34, 135, 220, 149), kLeftText);
        text(c, kFTiny, kDimDark,
             "SIGNAL LIGHTS EACH FRECKLE  \xC2\xB7  DRIFTS TOWARD LOUDER FRECKLES  \xC2\xB7  DOUBLE-CLICK TO RESCATTER",
             CRect(640, 136, 1286, 148), kRightText);
    }

    void drawSkyStars(CDrawContext* c) {
        for (int lane = 0; lane < kNumFreckles; ++lane) drawStar(c, lane);
    }

    void drawCards(CDrawContext* c) {
        for (int lane = 0; lane < kNumFreckles; ++lane) drawCard(c, lane);
    }

    void drawCard(CDrawContext* c, int lane) {
        const int row = lane / 4;
        const int col = lane % 4;
        const float x = kBoardX + col * kColPitch;
        const float y = kBoardY + row * kRowPitch;
        const int count = countNow();
        const bool active = lane < count;
        const bool hovered = lane == hoverLane_;
        const CRect card(x, y, x + kCardW, y + kCardH);

        const CColor fill =
            active ? (hovered ? CColor(27, 35, 48) : kPanel)
                   : (hovered ? CColor(23, 29, 41) : CColor(17, 22, 31));
        fillRoundRect(c, card, 9, fill);
        if (hovered) {
            fillRoundRect(c, CRect(x + 1.5f, y + 10, x + 4.5f, y + 30), 1.5f, kAmber);
        }
        strokeRoundRect(c, card, 9,
                        hovered ? kAmber : (active ? CColor(46, 58, 78) : CColor(30, 37, 50)),
                        hovered ? 1.6f : 1.0f);

        char title[32];
        std::snprintf(title, sizeof(title), "FRECKLE %02d", lane + 1);
        text(c, kFCardTitle,
             active ? (hovered ? kAmberLight : kAmber)
                    : (hovered ? CColor(196, 164, 118) : CColor(104, 114, 130)),
             title, CRect(x + 11, y + 4, x + 160, y + 21), kLeftText);

        const bool synced = norm(kMasterSync) >= 0.5f;
        const ParamID panId = laneParamId(lane, kLanePan);
        const bool panHover = hover_.kind == HitKind::Knob && hover_.param == panId;
        text(c, kFTiny, panHover ? kText : kDimDark, "PAN",
             CRect(x + 166, y + 6, x + 194, y + 18), kRightText);
        drawKnob(c, x + kPanKnobX, y + kPanKnobY, 8.5f, 6.0f, norm(panId), active, kTeal,
                 panHover, false, panHover ? 2.4f : 1.8f);

        static const int kRow1Kinds[5] = {kLaneTime, kLaneFeedback, kLaneVolume, kLaneCutoff,
                                          kLaneResonance};
        static const int kRow2Kinds[5] = {kLaneAttack, kLaneDecay, kLaneSustain, kLaneRelease,
                                          kLaneEnvAmount};
        static const char* const kRow1Labels[5] = {"TIME", "FEEDBACK", "VOLUME", "CUTOFF",
                                                   "RESO"};
        static const char* const kRow2Labels[5] = {"ATTACK", "DECAY", "SUSTAIN", "RELEASE",
                                                   "ENV AMT"};

        for (int rowK = 0; rowK < 2; ++rowK) {
            for (int j = 0; j < 5; ++j) {
                const float cx = x + 31.2f + j * kKnobPitchX;
                const float cy = y + (rowK == 0 ? kKnobRow1Y : kKnobRow2Y);
                int kind = rowK == 0 ? kRow1Kinds[j] : kRow2Kinds[j];
                bool timeSynced = false;
                if (kind == kLaneTime && synced) {
                    kind = kLaneDivision;
                    timeSynced = true;
                }
                const ParamID pid = laneParamId(lane, kind);
                const float n = norm(pid);
                const bool kh = hover_.kind == HitKind::Knob && hover_.param == pid;
                drawKnob(c, cx, cy, 15.5f, 11.0f, n, active, kAmber, kh, false,
                         kh ? 3.6f : 3.0f);

                const char* label = rowK == 0 ? kRow1Labels[j] : kRow2Labels[j];
                const CColor labelCol =
                    active ? (kh ? kText : kDim)
                           : (kh ? CColor(168, 156, 132) : kDimDark);
                text(c, kh ? kFLabelBold : kFLabel, labelCol, label,
                     CRect(cx - 23, cy + 16.5f, cx + 23, cy + 27.5f), kCenterText);

                std::string val =
                    formatParamValue(pid, normalizedToPlain(pid, static_cast<double>(n)));
                if (timeSynced) {
                    const double macro =
                        normalizedToPlain(kDelayMacro, norm(kDelayMacro));
                    const int div = effectiveDivision(
                        static_cast<int>(std::lround(
                            normalizedToPlain(pid, static_cast<double>(n)))),
                        macro);
                    val = divisionName(div);
                }
                CColor vc;
                if (!active) {
                    vc = kh ? CColor(206, 198, 178) : CColor(126, 134, 150);
                } else if (timeSynced) {
                    vc = kh ? kTealLight : kTeal;
                } else {
                    vc = kh ? kAmberLight : kText;
                }
                text(c, kFValue, vc, val, CRect(cx - 23.5f, cy + 26.5f, cx + 23.5f, cy + 39.5f),
                     kCenterText);
            }
        }
    }

    void drawVU(CDrawContext* c, float x, float y) {
        // Bezel and warm backlit face
        fillRoundRect(c, CRect(x + 12, y + 146, x + 170, y + 310), 6, CColor(10, 13, 19));
        strokeRoundRect(c, CRect(x + 12, y + 146, x + 170, y + 310), 6, CColor(48, 58, 76),
                        1.4f);
        const CRect face(x + 16, y + 150, x + 166, y + 306);
        fillRoundRect(c, face, 3, CColor(233, 207, 148));
        fillRoundRect(c, CRect(x + 16, y + 150, x + 166, y + 170), 3, CColor(243, 222, 174));
        // Warm edges for a backlit look
        fillRoundRect(c, CRect(x + 16, y + 150, x + 22, y + 306), 2, alpha(CColor(176, 132, 72), 70));
        fillRoundRect(c, CRect(x + 160, y + 150, x + 166, y + 306), 2, alpha(CColor(176, 132, 72), 70));
        strokeRoundRect(c, face, 3, CColor(118, 90, 48), 1.4f);

        const float px = x + 91.0f;
        const float py = y + 296.0f;
        const float arcR = 86.0f;
        auto vuAngle = [](float vu) {
            return -52.0f + (std::clamp(vu, -20.0f, 3.0f) + 20.0f) / 23.0f * 98.0f;
        };
        const float zeroDeg = vuAngle(0.0f);
        const float maxDeg = vuAngle(3.0f);
        const float minDeg = vuAngle(-20.0f);

        c->setLineWidth(2.2f);
        c->setFrameColor(CColor(46, 34, 26));
        c->drawArc(CRect(px - arcR, py - arcR, px + arcR, py + arcR),
                   static_cast<double>(minDeg - 90.0f), static_cast<double>(zeroDeg - 90.0f),
                   kDrawStroked);
        c->setFrameColor(CColor(178, 42, 32));
        c->setLineWidth(3.0f);
        c->drawArc(CRect(px - arcR, py - arcR, px + arcR, py + arcR),
                   static_cast<double>(zeroDeg - 90.0f), static_cast<double>(maxDeg - 90.0f),
                   kDrawStroked);

        static const float kTicks[] = {-20, -10, -7, -5, -3, -2, -1, 0, 1, 2, 3};
        for (float v : kTicks) {
            const float deg = vuAngle(v);
            const bool major = v == -20 || v == -10 || v == -7 || v == -5 || v == -3 ||
                               v == -1 || v == 0 || v == 3;
            const CPoint p0 = vuPoint(px, py, 84.0f, deg);
            const CPoint p1 = vuPoint(px, py, major ? 76.0f : 79.0f, deg);
            c->setFrameColor(v >= 0.0f ? CColor(150, 34, 28) : CColor(52, 38, 28));
            c->setLineWidth(major ? 1.5f : 1.0f);
            c->drawLine(p0, p1);
        }
        static const char* const kTickLabels[] = {"-20", "-10", "-7", "-5", "-3", "-1", "0", "+3"};
        static const float kTickValues[] = {-20, -10, -7, -5, -3, -1, 0, 3};
        for (size_t i = 0; i < 8; ++i) {
            const CPoint lp = vuPoint(px, py, 62.0f, vuAngle(kTickValues[i]));
            const bool zero = kTickValues[i] == 0.0f;
            text(c, kFVUScale,
                 kTickValues[i] >= 0.0f ? CColor(146, 32, 26) : CColor(58, 42, 30),
                 kTickLabels[i],
                 CRect(lp.x - 11, lp.y - 5, lp.x + 11, lp.y + 5), kCenterText);
            if (zero) {
                // small underline for 0 VU
                c->setFrameColor(CColor(146, 32, 26));
                c->setLineWidth(1.2f);
                c->drawLine(CPoint(lp.x - 4, lp.y + 5.5f), CPoint(lp.x + 4, lp.y + 5.5f));
            }
        }

        text(c, kFTiny, CColor(112, 84, 48), "VU", CRect(x + 25, y + 158, x + 48, y + 171),
             kLeftText);
        text(c, kFTiny, CColor(48, 36, 28), "L", CRect(x + 124, y + 158, x + 132, y + 171),
             kCenterText);
        text(c, kFTiny, CColor(154, 52, 38), "R", CRect(x + 140, y + 158, x + 148, y + 171),
             kCenterText);

        // Needles
        const float len = 94.0f;
        for (int ch = 0; ch < 2; ++ch) {
            const float vu = std::clamp(ch == 0 ? vuNeedle_[0] : vuNeedle_[1], -20.0f, 3.0f);
            const float deg = vuAngle(vu);
            const CPoint tip = vuPoint(px, py, len, deg);
            const CPoint tail = vuPoint(px, py, -9.0f, deg);
            c->setFrameColor(ch == 0 ? CColor(38, 30, 26) : CColor(170, 54, 38));
            c->setLineWidth(1.8f);
            c->drawLine(tail, tip);
        }
        fillCircle(c, px, py, 6.0f, CColor(56, 42, 30));
        fillCircle(c, px, py, 2.6f, CColor(152, 120, 74));

        // Digital readout under the window
        fillRoundRect(c, CRect(x + 12, y + 316, x + 170, y + 342), 4, CColor(11, 15, 22));
        strokeRoundRect(c, CRect(x + 12, y + 316, x + 170, y + 342), 4, CColor(40, 50, 66),
                        1.0f);
        const float dL = std::max(-20.0f, vuNeedle_[0]);
        const float dR = std::max(-20.0f, vuNeedle_[1]);
        char buf[64];
        std::snprintf(buf, sizeof(buf), "L %5.1f   R %5.1f  VU", dL, dR);
        text(c, kFReadout, CColor(255, 214, 150), buf,
             CRect(x + 16, y + 320, x + 166, y + 338), kCenterText);
    }

    void drawStatus(CDrawContext* c, float x, float y) {
        fillRoundRect(c, CRect(x + 14, y + 352, x + 166, y + 522), 6, CColor(14, 19, 27));
        strokeRoundRect(c, CRect(x + 14, y + 352, x + 166, y + 522), 6, CColor(34, 44, 59),
                        1.0f);
        text(c, kFLabelBold, CColor(118, 190, 182), "FIELD STATUS",
             CRect(x + 24, y + 360, x + 156, y + 373), kLeftText);
        c->setFrameColor(CColor(32, 42, 56));
        c->setLineWidth(1.0f);
        c->drawLine(CPoint(x + 24, y + 377), CPoint(x + 156, y + 377));

        const int count = countNow();
        const float bpm = ctrl_->meterTempo();
        char activeBuf[24];
        std::snprintf(activeBuf, sizeof(activeBuf), "%02d / 16", count);
        char tempoBuf[24];
        std::snprintf(tempoBuf, sizeof(tempoBuf), "%.1f BPM", bpm > 0.0f ? bpm : 120.0f);
        const std::string values[6] = {
            activeBuf,
            formatParamValue(kScatter, normalizedToPlain(kScatter, norm(kScatter))),
            formatParamValue(kDryWet, normalizedToPlain(kDryWet, norm(kDryWet))),
            formatParamValue(kGateThreshold,
                             normalizedToPlain(kGateThreshold, norm(kGateThreshold))),
            tempoBuf,
            formatParamValue(kReverbMix, normalizedToPlain(kReverbMix, norm(kReverbMix)))
        };
        static const char* const kLabels[6] = {"ACTIVE", "SCATTER", "DRY / WET", "GATE",
                                               "TEMPO", "REVERB"};
        for (int i = 0; i < 6; ++i) {
            const float yy = y + 386.0f + static_cast<float>(i) * 22.0f;
            text(c, kFLabel, kDim, kLabels[i], CRect(x + 24, yy, x + 92, yy + 13), kLeftText);
            text(c, kFStatus, i == 0 ? kAmberLight : kText, values[i],
                 CRect(x + 84, yy, x + 156, yy + 13), kRightText);
        }
    }

    void drawFader(CDrawContext* c, float x, float y) {
        const float fx = kFaderX;
        const float top = kFaderTop;
        const float bottom = kFaderBottom;
        const float n = std::clamp(norm(kOutputLevel), 0.0f, 1.0f);
        const float hy = bottom - n * (bottom - top);
        const bool hov = hover_.kind == HitKind::Fader || faderDrag_;

        text(c, kFLabelBold, hov ? kAmberLight : kDim, "LEVEL",
             CRect(fx - 40, top - 22, fx + 40, top - 10), kCenterText);

        // Groove
        fillRoundRect(c, CRect(fx - 5, top - 6, fx + 5, bottom + 6), 5, CColor(10, 14, 20));
        strokeRoundRect(c, CRect(fx - 5, top - 6, fx + 5, bottom + 6), 5, CColor(42, 52, 68),
                        1.0f);
        // Active portion below the handle
        fillRoundRect(c, CRect(fx - 2.5f, hy, fx + 2.5f, bottom), 2.5f, CColor(62, 140, 134));

        static const double kMarks[] = {12.0, 6.0, 0.0, -6.0, -12.0, -24.0, -36.0, -48.0, -60.0};
        for (double v : kMarks) {
            const float t = static_cast<float>((v + 60.0) / 72.0);
            const float yy = bottom - t * (bottom - top);
            const bool zero = std::abs(v) < 1e-6;
            c->setFrameColor(zero ? kAmber : CColor(86, 98, 118));
            c->setLineWidth(zero ? 2.0f : 1.2f);
            c->drawLine(CPoint(fx + 7, yy), CPoint(fx + (zero ? 14.0f : 12.0f), yy));
            char buf[16];
            if (v > 0.0) std::snprintf(buf, sizeof(buf), "+%.0f", v);
            else std::snprintf(buf, sizeof(buf), "%.0f", v);
            text(c, zero ? kFLabelBold : kFLabel, zero ? kAmberLight : kDim, buf,
                 CRect(fx + 17, yy - 5.5f, fx + 58, yy + 5.5f), kLeftText);
        }

        // Handle
        const CRect handle(fx - 15, hy - 7, fx + 15, hy + 7);
        fillRoundRect(c, handle, 4, hov ? CColor(240, 243, 247) : CColor(203, 211, 220));
        strokeRoundRect(c, handle, 4, hov ? kAmberLight : CColor(88, 100, 118), 1.2f);
        c->setFrameColor(CColor(52, 62, 78));
        c->setLineWidth(2.0f);
        c->drawLine(CPoint(fx - 9, hy), CPoint(fx + 9, hy));

        // Readout under the fader
        const std::string val =
            formatParamValue(kOutputLevel,
                             normalizedToPlain(kOutputLevel, static_cast<double>(n)));
        text(c, kFValue, hov ? kAmberLight : kText, val,
             CRect(fx - 50, y + 570, fx + 50, y + 584), kCenterText);
    }

    void drawStrip(CDrawContext* c) {
        const float x = kStripX;
        const float y = kStripY;
        fillRoundRect(c, CRect(x, y, x + kStripW, y + kStripH), 10, CColor(20, 26, 36));
        strokeRoundRect(c, CRect(x, y, x + kStripW, y + kStripH), 10, CColor(38, 48, 64),
                        1.0f);

        // ---- Reverb section
        text(c, kFSection, CColor(122, 196, 188), "REVERB", CRect(x + 16, y + 11, x + 120, y + 25),
             kLeftText);
        text(c, kFTiny, kDimDark, "OUTPUT STAGE", CRect(x + 120, y + 12, x + 246, y + 24),
             kRightText);

        static const int kRevParams[4] = {kReverbMix, kReverbSize, kReverbDamping,
                                          kReverbPreDelay};
        static const char* const kRevLabels[4] = {"MIX", "SIZE", "DAMP", "PRE"};
        for (int j = 0; j < 4; ++j) {
            const float cx = x + 35.0f + static_cast<float>(j) * 63.0f;
            const float cy = y + 64.0f;
            const ParamID pid = kRevParams[j];
            const float n = norm(pid);
            const bool kh = hover_.kind == HitKind::Knob && hover_.param == pid;
            drawKnob(c, cx, cy, 19.5f, 13.0f, n, true, kTeal, kh, false, kh ? 3.7f : 3.1f);
            text(c, kh ? kFLabelBold : kFLabel, kh ? kText : kDim, kRevLabels[j],
                 CRect(cx - 29, y + 86, cx + 29, y + 97), kCenterText);
            text(c, kFValue, kh ? kTealLight : kText,
                 formatParamValue(pid, normalizedToPlain(pid, static_cast<double>(n))),
                 CRect(cx - 29, y + 96, cx + 29, y + 109), kCenterText);
        }

        c->setFrameColor(CColor(34, 44, 59));
        c->setLineWidth(1.0f);
        c->drawLine(CPoint(x + 14, y + 121), CPoint(x + 246, y + 121));

        // ---- Output section
        text(c, kFSection, kAmber, "OUTPUT", CRect(x + 16, y + 127, x + 110, y + 141),
             kLeftText);
        const bool clip = ctrl_->meterClip();
        text(c, kFLabelBold, clip ? kClipRed : kDimDark, "CLIP",
             CRect(x + 180, y + 127, x + 225, y + 140), kRightText);
        if (clip) fillCircle(c, x + 237, y + 133.5f, 10.0f, alpha(kClipRed, 60));
        fillCircle(c, x + 237, y + 133.5f, 5.0f, clip ? kClipRed : CColor(72, 38, 36));
        c->setFrameColor(clip ? CColor(255, 170, 150) : CColor(104, 56, 50));
        c->setLineWidth(1.0f);
        c->drawEllipse(CRect(x + 232, y + 128.5f, x + 242, y + 138.5f), kDrawStroked);

        drawVU(c, x, y);
        drawStatus(c, x, y);
        drawFader(c, x, y);
    }

    void drawTooltip(CDrawContext* c, const std::string& s, CCoord mx, CCoord my) {
        const float w = 22.0f + 6.7f * static_cast<float>(s.size());
        const float h = 24.0f;
        float tx = static_cast<float>(mx) + 16.0f;
        float ty = static_cast<float>(my) + 22.0f;
        if (tx + w > kCanvasW - 6.0f) tx = static_cast<float>(mx) - w - 12.0f;
        if (ty + h > kCanvasH - 6.0f) ty = static_cast<float>(my) - h - 12.0f;
        tx = std::clamp(tx, 6.0f, static_cast<float>(kCanvasW) - w - 6.0f);
        ty = std::clamp(ty, 6.0f, static_cast<float>(kCanvasH) - h - 6.0f);
        const CRect box(tx, ty, tx + w, ty + h);
        fillRoundRect(c, box, 5, CColor(14, 19, 28, 246));
        strokeRoundRect(c, box, 5, CColor(104, 126, 152), 1.0f);
        text(c, kFTooltip, CColor(240, 236, 226), s,
             CRect(tx + 10, ty + 1, tx + w - 6, ty + h - 1), kLeftText);
    }

    // ---------------------------------------------------------------- state

    FreckulatorController* ctrl_ = nullptr;
    std::mt19937 rng_;
    std::array<Star, kNumFreckles> stars_{};
    std::vector<BgStar> bgStars_;

    float elapsed_ = 0.0f;
    std::array<float, kNumFreckles> starAmp_{};
    std::array<float, kNumFreckles> starSide_{};
    std::array<float, kNumFreckles> starFlash_{};
    float vuNeedle_[2] = {-80.0f, -80.0f};

    CPoint mouse_{-1000, -1000};
    bool mouseInside_ = false;

    Hit hover_{};
    int hoverStarLane_ = -1;
    int hoverLane_ = -1;

    ParamID dragParam_ = -1;
    float dragStartNorm_ = 0.0f;
    CCoord dragStartY_ = 0;
    bool faderDrag_ = false;
    float faderStartNorm_ = 0.0f;

    bool randomizeHeld_ = false;
    float randomizeAccum_ = 0.0f;
    float randomizeFlash_ = 0.0f;

    SharedPointer<CBitmap> boardCache_;
    std::array<double, kNumParams> boardSnapshot_{};
    int boardCount_ = -1;
    int boardHoverKind_ = -1;
    int boardHoverParam_ = -2;
    int boardHoverLane_ = -2;
};

} // namespace frkui

using namespace frkui;

FreckulatorEditor::FreckulatorEditor(void* controller)
: VSTGUIEditor(controller, new ViewRect(0, 0, kCanvasW, kCanvasH)) {
    setIdleRate(33);
}

FreckulatorEditor::~FreckulatorEditor() {
    if (frame) close();
    view_ = nullptr;
}

bool PLUGIN_API FreckulatorEditor::open(void* parent, const PlatformType& platformType) {
    if (frame) return false;
    auto* ctrl = static_cast<FreckulatorController*>(getController());
    if (!ctrl) return false;
    frame = new CFrame(CRect(0, 0, kCanvasW, kCanvasH), this);
    view_ = new FreckulatorView(CRect(0, 0, kCanvasW, kCanvasH), ctrl);
    frame->addView(view_);
    if (!frame->open(parent, platformType)) {
        view_ = nullptr;
        frame->forget();
        frame = nullptr;
        return false;
    }
    return true;
}

void PLUGIN_API FreckulatorEditor::close() {
    view_ = nullptr;
    if (frame) {
        frame->forget();
        frame = nullptr;
    }
}

CMessageResult FreckulatorEditor::notify(CBaseObject* sender, const char* message) {
    if (message == CVSTGUITimer::kMsgTimer) {
        if (view_) view_->tick();
        if (frame) frame->idle();
        return kMessageNotified;
    }
    return VSTGUIEditor::notify(sender, message);
}

} // namespace Vst
} // namespace Steinberg
