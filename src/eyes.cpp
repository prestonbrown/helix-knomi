// SPDX-License-Identifier: GPL-3.0-or-later
#include "eyes.h"

#include <cmath>

namespace knomi::eyes {

namespace {

constexpr float kPi = 3.14159265f;
constexpr const char* kMoodNames[kMoodCount] = {"neutral", "sideeye", "pleased", "hearts", "glum",
                                                "asleep",  "dizzy",   "startled", "cooling", "peek"};

uint32_t xorshift(uint32_t& s) {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}

float smooth(float u) {
    u = u < 0 ? 0 : (u > 1 ? 1 : u);
    return u * u * (3 - 2 * u);
}

enum class Gaze { Dart, Side, Down, Center, Jitter, Slow, Peek };

struct Pose {
    float drop = 0, tilt = 0, rise = 0;  // lids, as fractions of the eye's height
    float brow_y = 0, brow_asym = 0, brow_tilt = 0;
    float eye_scale = 1, pupil_scale = 1;
    Closed closed = Closed::No;
    Pupil pupil = Pupil::Normal;
    Gaze gaze = Gaze::Dart;
    bool blush = false, tear = false, sweat = false, blinks = true;
    float blink_len = 0.2f;
};

Pose pose_for(Mood m) {
    Pose p;
    switch (m) {
        case Mood::Neutral: break;
        case Mood::SideEye: p.drop = 0.42f; p.rise = 0.08f; p.brow_y = 5; p.brow_asym = -9; p.gaze = Gaze::Side; break;
        case Mood::Pleased: p.closed = Closed::Happy; p.brow_y = -7; p.blush = true; p.blinks = false; break;
        case Mood::Hearts: p.brow_y = -6; p.gaze = Gaze::Center; p.pupil = Pupil::Heart; p.blinks = false; break;
        case Mood::Glum: p.drop = 0.26f; p.tilt = 0.55f; p.brow_tilt = 1; p.brow_y = 2; p.gaze = Gaze::Down; p.tear = true; break;
        case Mood::Asleep: p.closed = Closed::Sleep; p.brow_y = 5; p.blinks = false; break;
        case Mood::Dizzy: p.gaze = Gaze::Center; p.pupil = Pupil::Spiral; p.blinks = false; break;
        case Mood::Startled: p.eye_scale = 1.12f; p.pupil_scale = 0.62f; p.brow_y = -11; p.gaze = Gaze::Jitter; p.blinks = false; break;
        case Mood::Cooling: p.drop = 0.36f; p.rise = 0.08f; p.brow_y = 3; p.gaze = Gaze::Slow; p.sweat = true; p.blink_len = 0.5f; break;
        case Mood::Peek: p.gaze = Gaze::Peek; break;
    }
    return p;
}

bool is_night(float clock_s) {
    return clock_s >= 0.0f && (clock_s >= kNightFromS || clock_s < kNightToS);
}

}  // namespace

Look look_for_setting(const std::string& name, float pick, Look current) {
    for (int i = 0; i < kLookCount; i++)
        if (name == kLookNames[i]) return static_cast<Look>(i);
    // One of the other looks, evenly.
    int i = static_cast<int>(pick * (kLookCount - 1));
    i = i < 0 ? 0 : (i >= kLookCount - 1 ? kLookCount - 2 : i);
    if (i >= static_cast<int>(current)) i++;
    return static_cast<Look>(i);
}

const char* to_string(Mood m) { return kMoodNames[static_cast<int>(m)]; }

bool parse_mood(const std::string& name, Mood* out) {
    for (int i = 0; i < kMoodCount; i++) {
        if (name != kMoodNames[i]) continue;
        *out = static_cast<Mood>(i);
        return true;
    }
    return false;
}

// ---- Director ----

Director::Director(uint32_t seed) : rng_(seed ? seed : 1) {
    next_beat_s_ = kBeatMinS + rand01() * (kBeatMaxS - kBeatMinS);
}

float Director::rand01() { return (xorshift(rng_) & 0xFFFFFF) / 16777216.0f; }

void Director::force(Mood m) {
    forced_ = true;
    mood_ = m;
    mood_age_ = 0.0f;
}

Mood Director::background(const DirectorInput& in) const {
    if (after_ == After::Failed && idle_s_ < kGlumS) return Mood::Glum;
    if (after_ == After::Finished && idle_s_ < kPleasedS) return idle_s_ < kHeartsS ? Mood::Hearts : Mood::Pleased;
    if (cooling_) return Mood::Cooling;
    if (is_night(in.clock_s)) return Mood::Asleep;
    return Mood::Neutral;
}

void Director::update(const DirectorInput& in, float dt) {
    // A cancel or an error seen happen (not one already there when the printer came online)
    // makes the next Idle glum; a Done that ends in Idle makes it pleased.
    offline_s_ = in.state == FaceState::Offline ? offline_s_ + dt : 0.0f;
    if (offline_s_ > kForgetOfflineS) {
        failed_ = false;
        after_ = After::Nothing;
    }
    if (in.state != FaceState::Offline) {
        const bool job_changed = job_known_ && in.job != last_job_;
        if (job_changed && in.job == JobState::Printing) {
            failed_ = false;
            after_ = After::Nothing;
        }
        if (job_changed && in.job == JobState::Cancelled) failed_ = true;
        if (in.state == FaceState::Error && last_state_ != FaceState::Error && last_state_ != FaceState::Offline)
            failed_ = true;
        last_job_ = in.job;
        job_known_ = true;
    }
    if (in.state == FaceState::Idle && last_state_ != FaceState::Idle) {
        if (last_state_ == FaceState::Done) {
            after_ = After::Finished;
            idle_s_ = 0.0f;
        } else if (failed_) {
            after_ = After::Failed;
            idle_s_ = 0.0f;
        }
        failed_ = false;
    }
    last_state_ = in.state;
    if (in.state != FaceState::Idle) return;

    mood_age_ += dt;
    if (forced_) return;
    idle_s_ += dt;
    cooling_ = in.bed_c >= (cooling_ ? kWarmBedC - kWarmBedHysteresisC : kWarmBedC);

    const float a = std::hypot(in.accel_x, in.accel_y);
    if (a > kJoltG) {
        shake_s_ += dt;
        if (beat_ != Mood::Dizzy) {
            beat_ = Mood::Startled;
            beat_left_s_ = kStartledS;
        }
        if (shake_s_ > kDizzyAfterS) {
            beat_ = Mood::Dizzy;
            beat_left_s_ = kDizzyS;
            shake_s_ = kDizzyAfterS;
        }
    } else {
        shake_s_ = std::fmax(0.0f, shake_s_ - dt * 0.5f);
    }

    if (beat_ != Mood::Neutral) {
        beat_left_s_ -= dt;
        if (beat_left_s_ <= 0.0f) beat_ = Mood::Neutral;
    }
    const Mood bg = background(in);
    if (beat_ == Mood::Neutral && (bg == Mood::Neutral || bg == Mood::Cooling)) {
        next_beat_s_ -= dt;
        if (next_beat_s_ <= 0.0f) {
            const bool side = rand01() < 0.6f;
            beat_ = side ? Mood::SideEye : Mood::Peek;
            beat_left_s_ = side ? kSideEyeS : kPeekS;
            next_beat_s_ = kBeatMinS + rand01() * (kBeatMaxS - kBeatMinS);
        }
    }
    const Mood m = beat_ != Mood::Neutral ? beat_ : bg;
    if (m != mood_) {
        mood_ = m;
        mood_age_ = 0.0f;
    }
}

// ---- Animator ----

Animator::Animator(uint32_t seed) : rng_(seed ? seed : 7) {}

float Animator::rand01() { return (xorshift(rng_) & 0xFFFFFF) / 16777216.0f; }

Frame Animator::step(Mood mood, float age, float dt, Look look, bool brows) {
    const Pose p = pose_for(mood);
    t_ += dt;

    // Lids, brows and sizes ease to the new pose; the pupils' kind and closed eyes switch.
    const float k = eased_ ? 1.0f - std::exp(-dt / 0.12f) : 1.0f;
    drop_ += (p.drop - drop_) * k;
    tilt_ += (p.tilt - tilt_) * k;
    rise_ += (p.rise - rise_) * k;
    brow_y_ += (p.brow_y - brow_y_) * k;
    brow_asym_ += (p.brow_asym - brow_asym_) * k;
    brow_tilt_ += (p.brow_tilt - brow_tilt_) * k;
    eye_scale_ += (p.eye_scale - eye_scale_) * k;
    pupil_scale_ += (p.pupil_scale - pupil_scale_) * k;

    float close = 0.0f;
    if (!p.blinks) {
        blink_t_ = -1.0f;
    } else {
        next_blink_s_ -= dt;
        if (blink_t_ < 0.0f && next_blink_s_ <= 0.0f) {
            blink_t_ = 0.0f;
            next_blink_s_ = 3.0f + rand01() * 3.0f;
        }
        if (blink_t_ >= 0.0f) {
            blink_t_ += dt;
            if (blink_t_ >= p.blink_len) blink_t_ = -1.0f;
            else close = std::sin(kPi * blink_t_ / p.blink_len);
        }
    }

    // Darts: hold a spot, then move to the next in 0.12 s.
    next_dart_s_ -= dt;
    if (next_dart_s_ <= 0.0f) {
        gx_from_ = gx_from_ + (gx_to_ - gx_from_) * smooth(dart_t_ / 0.12f);
        gy_from_ = gy_from_ + (gy_to_ - gy_from_) * smooth(dart_t_ / 0.12f);
        gx_to_ = rand01() * 2 - 1;
        gy_to_ = (rand01() * 2 - 1) * 0.6f;
        dart_t_ = 0.0f;
        next_dart_s_ = 0.8f + rand01() * 2.2f;
    }
    dart_t_ += dt;
    const float u = smooth(dart_t_ / 0.12f);
    const float dx = gx_from_ + (gx_to_ - gx_from_) * u, dy = gy_from_ + (gy_to_ - gy_from_) * u;

    const bool pixel = look == Look::Pixel;
    const float W = (pixel ? 48.0f : 52.0f) * eye_scale_, H = (pixel ? 64.0f : 70.0f) * eye_scale_;
    const float DX = pixel ? 48.0f : 46.0f;
    float ey = pixel ? 104.0f : 100.0f;  // where the pose wants the eyes; ey_ follows

    Frame f;
    f.look = look;
    f.pupil = p.pupil;

    float tx = dx, ty = dy;
    switch (p.gaze) {
        case Gaze::Dart: break;
        case Gaze::Side: tx = std::tanh(4.0f * std::sin(age * 0.9f)); ty = 0.15f; break;
        case Gaze::Down: tx = dx * 0.4f; ty = 0.8f; break;
        case Gaze::Center: tx = 0; ty = 0; break;
        case Gaze::Jitter: tx = dx * 0.25f; ty = -0.3f; break;
        case Gaze::Slow: tx = std::sin(age * 0.6f) * 0.5f; ty = 0.2f; break;
        case Gaze::Peek: {
            // Sink out of sight, rise under the clock, glance up at it, sink again; the
            // eyes slide back up once the peek is over.
            const float ph = std::fmod(age, kPeekS);
            const float up = ph < 1.3f ? 0 : ph < 2.3f ? smooth(ph - 1.3f) : ph < 6.5f ? 1 : ph < 7.3f ? 1 - smooth((ph - 6.5f) / 0.8f) : 0;
            ey = 272.0f - up * 96.0f;
            if (ph > 4.6f && ph < 6.2f) { tx = 0; ty = -1; }
            f.big_clock = true;
            break;
        }
    }
    // Eyes slide to a new height (a peek starting or ending) rather than jump.
    ey_ = eased_ ? ey_ + (ey - ey_) * (1.0f - std::exp(-dt / 0.3f)) : ey;
    eased_ = true;
    ey = ey_;
    const float gk = 1.0f - std::exp(-dt / 0.05f);
    gx_ += (tx - gx_) * gk;
    gy_ += (ty - gy_) * gk;

    const float base_pr = look == Look::Layers ? 14.0f : look == Look::Classic ? 18.0f : look == Look::Pixel ? 13.0f : 15.0f;
    const float tt = static_cast<float>(std::fmod(t_, 3600.0));  // for periodic motion
    const float jitter = mood == Mood::Startled ? std::sin(tt * 47.0f) * 1.6f * std::fmax(0.0f, 1.0f - age * 1.5f) : 0.0f;
    const float room = std::fmax(0.0f, 1.0f - drop_ - rise_);
    const float drop = drop_ + room * close * 0.85f, rise = rise_ + room * close * 0.15f;
    const float ph = std::fmod(age, 1.1f) / 1.1f;
    const float thump = std::exp(-std::pow((ph - 0.1f) / 0.06f, 2.0f)) + 0.6f * std::exp(-std::pow((ph - 0.32f) / 0.06f, 2.0f));

    for (int i = 0; i < 2; i++) {
        const float s = i == 0 ? -1.0f : 1.0f;
        Eye& e = f.eye[i];
        e.cx = kCenter + s * DX + jitter;
        e.cy = ey;
        e.w = W;
        e.h = H;
        e.r = look == Look::Classic ? W / 2 : 20.0f * eye_scale_;
        const float top = ey - H / 2, bot = ey + H / 2;
        const float lid = top + drop * H;
        e.lid_out = lid + tilt_ * H * 0.25f;
        e.lid_in = lid - tilt_ * H * 0.25f;
        e.low = bot - rise * H;
        e.pr = base_pr * pupil_scale_;
        e.px = e.cx + gx_ * (W / 2 - base_pr - 5.0f);
        e.py = e.cy + gy_ * (H / 2 - base_pr - 7.0f);
        e.spin = std::fmod(tt * 5.0f, 2.0f * kPi) * s;
        e.heart = 1.0f + 0.14f * thump;
        e.closed = p.closed;
        if (p.closed == Closed::Sleep) {
            const float br = std::sin(tt * 1.3f) * 3.0f;
            e.line_y0 = ey + 4 + br;
            e.line_yc = ey + 20 + br;
        } else if (p.closed == Closed::Happy) {
            const float br = -std::fabs(std::sin(age * 3.2f)) * 7.0f;
            e.line_y0 = ey + 10 + br;
            e.line_yc = ey - 24 + br;
        }
        e.brow = brows;
        const float bt = mood == Mood::Dizzy ? s * 0.9f * std::sin(tt * 3.0f) : brow_tilt_;
        const float base = top - 14.0f + brow_y_ + (i == 1 ? brow_asym_ : 0.0f);
        e.bx0 = e.cx - s * W * 0.36f;
        e.bx1 = e.cx + s * W * 0.36f;
        e.by0 = base - bt * 6.0f;
        e.by1 = base + bt * 3.0f;
    }

    if (p.blush) {
        f.blush = true;
        f.blush_y = f.eye[0].cy + 28.0f;
    }
    if (p.tear) {
        const float tp = std::fmod(age, 3.4f) / 3.4f;
        if (tp > 0.35f) {
            const float q = (tp - 0.35f) / 0.65f;
            const Eye& e = f.eye[0];
            f.tear = {e.cx - e.w / 2 + 6.0f, e.cy + e.h / 2 - 2.0f + q * q * 70.0f, 6.0f};
        }
    }
    if (p.sweat) {
        const float sp = std::fmod(age, 2.6f) / 2.6f;
        const Eye& e = f.eye[1];
        f.sweat = {e.cx + e.w / 2 + 10.0f, e.cy - e.h / 2 + 8.0f + sp * 14.0f, 5.0f};
    }
    if (mood == Mood::Asleep) {
        const float sizes[3] = {14.0f, 19.0f, 25.0f};
        for (int i = 0; i < 3; i++) {
            const float q = std::fmod(tt / 3.2f + i / 3.0f, 1.0f);
            f.z[i] = {194.0f + q * 12.0f + std::sin(q * 7.0f) * 3.0f, 120.0f - q * 42.0f, sizes[i],
                      static_cast<int>(255.0f * (q < 0.15f ? q / 0.15f : 1.0f - q))};
        }
    }
    return f;
}

}  // namespace knomi::eyes
