#ifndef XLOCOMOTION_MOTION_H
#define XLOCOMOTION_MOTION_H
#pragma once
// What a Locomotion reads from its clips, the same in the editor's preview and in game (xLIONRender's States): a rhythm channel baked over a
// clip (its bone's contacts -> phase and touch-downs: Start in step, an exit at a touch-down) and a clip's frames as grounded poses (Start pose
// matched). Templates over the package and the skeleton's bones, so neither side's resource headers are needed here.
#include "dependencies/xAnimation/source/motion/xanimation_rhythm.h"
#include "dependencies/xAnimation/source/motion/xanimation_pose_match.h"
#include <vector>
#include <algorithm>
#include <cstdlib>
#include <string>

namespace xlocomotion::motion
{
    // R245: start in step or pose matched, decided by cost as motion matching does (Unreal PoseSearch's default features are the feet's
    // positions and velocities; Clavet 2016, Holden 2020 the same): pose match scores every bone's position and where it heads, and the
    // in-step start keeps its place unless pose match fits better by this margin (Unreal's continuing-pose bias plays the same part)
    inline constexpr float in_step_pose_margin_v = 0.05f;      // m, root mean square

    // Bone b's channel over clip c: its position per frame by forward kinematics, the clip's root motion put back (an in-place clip's planted
    // foot slides back at the walk's speed otherwise; ponytail: the root's turn is not, curved clips detect less)
    template<class T_PKG, class T_BONES>
    xanimation::rhythm::track BakeRhythm(const T_PKG& P, const T_BONES& Bones, int c, int b) noexcept
    {
        const auto& Clip = P.getClips()[std::size_t(c)]; const auto RM = P.getClipRootMotion(c);
        std::vector<xmath::fvec3> X(std::size_t(std::max(0, int(Clip.m_nFrames)))); std::vector<xmath::fmat4> W(Bones.size());
        for (int f = 0; f < int(Clip.m_nFrames); ++f)
        {
            const auto F = P.getClipFrame(c, f);
            for (int i = 0; i <= b; ++i) { const auto L = F[i].toMatrix(); W[std::size_t(i)] = Bones[std::size_t(i)].m_iParent < 0 ? L : W[std::size_t(Bones[std::size_t(i)].m_iParent)] * L; }   // (parents come first)
            X[std::size_t(f)] = W[std::size_t(b)].TransformPosition(xmath::fvec3(0, 0, 0));
            if (f < int(RM.size())) X[std::size_t(f)] = X[std::size_t(f)] + RM[std::size_t(f)];
        }
        return xanimation::rhythm::track::FromContacts(xanimation::FindContacts(X, Clip.m_FPS), Clip.m_FPS, int(Clip.m_nFrames), Clip.m_bLoop, X);     // (X: each touch-down's landing velocity, R244)
    }

    // Pose match's trajectory entry (R245): where the body goes, as motion matching weighs it (Unreal PoseSearch's trajectory channel, Holden's
    // future positions): its travel over this many seconds - without it a walking body matched a standing frame (Walk -> Stop pose matched to
    // Stop's last frame and skipped the stopping, loco_start_ab 2026-12-08)
    inline constexpr float trajectory_horizon_v = 0.5f;

    // Pose match never enters a clip that does not loop in its last this-many seconds: entering at the end plays none of it (Holden's motion
    // matching sample: ignore_range_end, 20 frames at 60 Hz). loco_start_ab 2026-12-08: Stop_InPlace's body hardly moves (~0.1 m/s by its
    // feet), so no feature tells its start from its standing end, and pose match entered at its last frame - skipping the stop
    inline constexpr float pose_match_ignore_end_v = 1.0f / 3.0f;

    // A clip's frames for pose match: each frame's grounded bone positions and one more entry after the bones - the body's travel over
    // trajectory_horizon_v, scaled by sqrt(bones) so it weighs as much as the whole pose (each channel the same weight, as Unreal's
    // default). The velocity it sums is read from the planted feet (pose_match::Trajectory), so an in-place clip still says where its body
    // goes and every clip is measured alike. No root motion and nothing ever planted: no trajectory.
    struct clip_poses { std::vector<std::vector<xmath::fvec3>> m_Frames; bool m_bTrajectory = false; };

    // Clip c's clip_poses (forward kinematics, the root's ground point removed); ponytail: the root's turn is not in the trajectory
    template<class T_PKG, class T_BONES>
    clip_poses GroundedPoses(const T_PKG& P, const T_BONES& Bones, int c) noexcept
    {
        const auto& Clip = P.getClips()[std::size_t(c)]; const auto RM = P.getClipRootMotion(c);
        const int n = std::max(0, int(Clip.m_nFrames)); const float W8 = std::sqrt(float(std::max<std::size_t>(1, Bones.size())));
        const bool bRM = int(RM.size()) >= n && n > 1;
        std::vector<std::vector<xmath::fvec3>> Out(static_cast<std::size_t>(n)); std::vector<xmath::fmat4> W(Bones.size()); std::vector<xmath::fvec3> RootVel;
        for (int f = 0; f < n; ++f)
        {
            const auto F = P.getClipFrame(c, f); auto& X = Out[std::size_t(f)]; X.resize(Bones.size());
            for (std::size_t i = 0; i < Bones.size(); ++i) { const auto L = F[i].toMatrix(); W[i] = Bones[i].m_iParent < 0 ? L : W[std::size_t(Bones[i].m_iParent)] * L; X[i] = W[i].TransformPosition(xmath::fvec3(0, 0, 0)); }
            xanimation::pose_match::Grounded(X);
            if (bRM)        // the root's velocity at f (m/s): its root motion to the next frame (the last: from the one before)
            { const int a = f + 1 < n ? f : f - 1; RootVel.push_back((RM[std::size_t(a + 1)] - RM[std::size_t(a)]) * Clip.m_FPS); }
        }
        // the body's velocity from the planted feet (root motion only when nothing plants): one measure for every clip, the root motion's
        // or not (JointTest 2026-12-08: Walk's feet 1.30 m/s vs its root motion 1.28, Run 3.7 vs 3.8; Stop_InPlace's ~0.1, no root motion)
        bool bAny = false; const auto Traj = xanimation::pose_match::Trajectory(Out, Clip.m_FPS, RootVel, &bAny);
        const bool bTraj = bRM || bAny;
        // the entry: the body's travel over the next trajectory_horizon_v seconds (Holden's / Unreal's future trajectory positions), a sum,
        // so the estimate's jumps as feet plant and lift do not reach the cost's velocity term (loco_start_ab 2026-12-08: the per-frame
        // velocity made in-step errors of 2.3 m RMS out of noise); a clip that does not loop travels no further past its end
        const int H = std::max(1, int(std::lround(trajectory_horizon_v * Clip.m_FPS)));
        if (bTraj) for (int f = 0; f < n; ++f)
        {
            xmath::fvec3 D(0, 0, 0);
            for (int k = 0; k < H; ++k) { int i = f + k; if (Clip.m_bLoop) i %= n; else if (i >= n) break; D = D + Traj[std::size_t(i)]; }
            Out[std::size_t(f)].push_back(D * (W8 / Clip.m_FPS));
        }
        return { std::move(Out), bTraj };
    }

    // How many entries of a frame two clips compare: the bones, and the trajectory only when both have one
    inline std::size_t Compared(const clip_poses& A, const clip_poses& B) noexcept
    {
        if (A.m_Frames.empty() || B.m_Frames.empty()) return 0;
        const std::size_t a = A.m_Frames[0].size() - (A.m_bTrajectory ? 1 : 0);
        return A.m_bTrajectory && B.m_bTrajectory ? a + 1 : a;
    }

    // The old clip's frame and the one after it, how fast it moves. At the last frame of a clip that does not loop: the two before it, and Late, how much later the pose is
    // than they say. (With itself for its next one a clip at its end stood still, and the new one was entered at its slowest moment: out of a roll on the wrong foot, 2026-12-25)
    struct now_frames { int m_Now = 0, m_Next = 0; float m_Late = 0; };
    inline now_frames NowFrames(int n, float FPS, bool bLoop, double T) noexcept
    {
        const int f = int(std::lround(T * FPS));
        if (bLoop) { const int a = ((f % n) + n) % n; return { a, (a + 1) % n, 0.0f }; }
        const int a = std::clamp(f, 0, n - 1);
        return a + 1 < n || n < 2 ? now_frames{ a, std::min(a + 1, n - 1), 0.0f } : now_frames{ n - 2, n - 1, 1.0f / std::max(1.0f, FPS) };
    }

    // The pose error (m, RMS) of starting the new clip at TNew, against the old clip's pose at Tb and where it heads; -1: unknown.
    // bBonesOnly: the bones alone, without the trajectory - the number a person reads as "cm off" (the choice weighs the trajectory too)
    inline float PoseErrorAt(const clip_poses& Old, float OldFPS, bool bOldLoop, double Tb, const clip_poses& New, float NewFPS, bool bNewLoop, float TNew, bool bBonesOnly = false, float Turn = 0) noexcept
    {
        std::size_t m = Compared(Old, New); if (!m) return -1;
        if (bBonesOnly) m = Old.m_Frames[0].size() - (Old.m_bTrajectory ? 1 : 0);
        const auto [f, f1, Late] = NowFrames(int(Old.m_Frames.size()), OldFPS, bOldLoop, Tb);
        return xanimation::pose_match::ErrorAt(New.m_Frames, NewFPS, bNewLoop, int(std::lround((TNew - Late) * NewFPS)), std::span(Old.m_Frames[std::size_t(f)]).first(m), std::span(Old.m_Frames[std::size_t(f1)]).first(m), 0.1f, Turn);
    }

    // Where a clip entered pose matched starts: the old clip's pose at time Tb (and its next frame: where it heads) searched in the new one
    // (seconds; -1: no match). Error: the match's error (m, RMS)
    inline float PoseMatchStart(const clip_poses& Old, float OldFPS, bool bOldLoop, double Tb, const clip_poses& New, float NewFPS, bool bNewLoop, float* pError = nullptr, bool bBonesOnly = false, float Turn = 0) noexcept
    {
        std::size_t m = Compared(Old, New); if (!m) return -1;
        if (bBonesOnly) m = Old.m_Frames[0].size() - (Old.m_bTrajectory ? 1 : 0);
        const auto [f, f1, Late] = NowFrames(int(Old.m_Frames.size()), OldFPS, bOldLoop, Tb);
        const auto M = xanimation::pose_match::Best(New.m_Frames, NewFPS, bNewLoop, std::span(Old.m_Frames[std::size_t(f)]).first(m), std::span(Old.m_Frames[std::size_t(f1)]).first(m), 0.1f, pose_match_ignore_end_v, Turn);
        if (M.m_Frame < 0) return -1;
        if (pError) *pError = M.m_Error;
        const float t = float(M.m_Time) + Late, Len = float(New.m_Frames.size()) / std::max(1.0f, NewFPS); return bNewLoop && t >= Len ? t - Len : t;
    }

    // R245: where the entered clip starts. TIn: the in-step start (-1: none); bPoseMatch: the state asks for pose match. The in-step start
    // stays unless pose match fits better by in_step_pose_margin_v AND both clips have a trajectory (GroundedPoses): without one pose match
    // cannot see where the body goes - loco_start_ab 2026-12-08: Walk -> Stop_InPlace without its trajectory pose matched the stop's last
    // frame in half the switches and skipped its stopping. m_Time -1: start at 0. The errors are the bones' alone (what "cm off" shows); the
    // choice is by the whole cost, the trajectory included
    // bBonesOnly: by the bones alone. For a loop that goes the same way at every moment: where the body heads tells its moments apart by the little its speed changes in a
    // step, and out of a faster clip (a jump, a roll) every one of them was entered at its fastest frame, whatever the feet did. The poses are laid on each other, turned up to
    // turned_apart_v: a roll that ends 15 degrees off its way fitted no moment of a run, and any (2026-12-25)
    inline constexpr float turned_apart_v = 0.5236f;
    struct start_choice { float m_Time = -1, m_InStepError = -1, m_PoseError = -1; bool m_bPoseMatched = false; };
    inline start_choice ChooseStart(float TIn, bool bPoseMatch, const clip_poses* pOld, float OldFPS, bool bOldLoop, double Tb, const clip_poses* pNew, float NewFPS, bool bNewLoop, bool bBonesOnly = false) noexcept
    {
        start_choice R; R.m_Time = TIn;
        if ((TIn < 0 && !bPoseMatch) || !pOld || !pNew) return R;
        float Err = -1; const float TP = PoseMatchStart(*pOld, OldFPS, bOldLoop, Tb, *pNew, NewFPS, bNewLoop, &Err, bBonesOnly, bBonesOnly ? turned_apart_v : 0.0f);
        const float InCost = TIn >= 0 ? PoseErrorAt(*pOld, OldFPS, bOldLoop, Tb, *pNew, NewFPS, bNewLoop, TIn, bBonesOnly, bBonesOnly ? turned_apart_v : 0.0f) : -1.0f;
        if (TIn >= 0) R.m_InStepError = PoseErrorAt(*pOld, OldFPS, bOldLoop, Tb, *pNew, NewFPS, bNewLoop, TIn, true);
        if (TP < 0) return R;
        R.m_PoseError = PoseErrorAt(*pOld, OldFPS, bOldLoop, Tb, *pNew, NewFPS, bNewLoop, TP, true);
        // measuring the rule (A/B with the motion trace): XLION_LOCO_START=instep | pose forces one side; unset: by cost
        static const std::string Force = [] { const char* p = std::getenv("XLION_LOCO_START"); return std::string(p ? p : ""); }();
        const bool bPose = TIn < 0 || (Force == "pose" ? true : Force == "instep" ? false : (bBonesOnly || (pOld->m_bTrajectory && pNew->m_bTrajectory)) && InCost >= 0 && InCost > Err + in_step_pose_margin_v);
        if (bPose) { R.m_Time = TP; R.m_bPoseMatched = true; }
        return R;
    }
}

#endif
