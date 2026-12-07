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

    // Clip c's frames as grounded bone positions (forward kinematics, the root's ground point removed): what pose match compares
    template<class T_PKG, class T_BONES>
    std::vector<std::vector<xmath::fvec3>> GroundedPoses(const T_PKG& P, const T_BONES& Bones, int c) noexcept
    {
        const auto& Clip = P.getClips()[std::size_t(c)];
        std::vector<std::vector<xmath::fvec3>> Out(std::size_t(std::max(0, int(Clip.m_nFrames)))); std::vector<xmath::fmat4> W(Bones.size());
        for (int f = 0; f < int(Clip.m_nFrames); ++f)
        {
            const auto F = P.getClipFrame(c, f); auto& X = Out[std::size_t(f)]; X.resize(Bones.size());
            for (std::size_t i = 0; i < Bones.size(); ++i) { const auto L = F[i].toMatrix(); W[i] = Bones[i].m_iParent < 0 ? L : W[std::size_t(Bones[i].m_iParent)] * L; X[i] = W[i].TransformPosition(xmath::fvec3(0, 0, 0)); }
            xanimation::pose_match::Grounded(X);
        }
        return Out;
    }

    // The pose error (m, RMS) of starting the new clip at TNew, against the old clip's pose at Tb and where it heads; -1: unknown
    inline float PoseErrorAt(const std::vector<std::vector<xmath::fvec3>>& Old, float OldFPS, bool bOldLoop, double Tb, const std::vector<std::vector<xmath::fvec3>>& New, float NewFPS, bool bNewLoop, float TNew) noexcept
    {
        if (Old.empty() || New.empty()) return -1;
        const int n = int(Old.size()); int f = int(std::lround(Tb * OldFPS));
        f = bOldLoop ? ((f % n) + n) % n : std::clamp(f, 0, n - 1); const int f1 = bOldLoop ? (f + 1) % n : std::min(f + 1, n - 1);
        return xanimation::pose_match::ErrorAt(New, NewFPS, bNewLoop, int(std::lround(TNew * NewFPS)), Old[std::size_t(f)], Old[std::size_t(f1)]);
    }

    // Where a clip entered pose matched starts: the old clip's pose at time Tb (and its next frame: where it heads) searched in the new one
    // (seconds; -1: no match). Error: the match's error (m, RMS)
    inline float PoseMatchStart(const std::vector<std::vector<xmath::fvec3>>& Old, float OldFPS, bool bOldLoop, double Tb, const std::vector<std::vector<xmath::fvec3>>& New, float NewFPS, bool bNewLoop, float* pError = nullptr) noexcept
    {
        if (Old.empty() || New.empty()) return -1;
        const int n = int(Old.size()); int f = int(std::lround(Tb * OldFPS));
        f = bOldLoop ? ((f % n) + n) % n : std::clamp(f, 0, n - 1); const int f1 = bOldLoop ? (f + 1) % n : std::min(f + 1, n - 1);
        const auto M = xanimation::pose_match::Best(New, NewFPS, bNewLoop, Old[std::size_t(f)], Old[std::size_t(f1)]);
        if (M.m_Frame < 0) return -1;
        if (pError) *pError = M.m_Error;
        return float(M.m_Time);
    }

    // R245: where the entered clip starts. TIn: the in-step start (-1: none); bPoseMatch: the state asks for pose match. With both clips'
    // poses, the in-step start stays unless pose match fits better by in_step_pose_margin_v. m_Time -1: start at 0
    struct start_choice { float m_Time = -1, m_InStepError = -1, m_PoseError = -1; bool m_bPoseMatched = false; };
    inline start_choice ChooseStart(float TIn, bool bPoseMatch, const std::vector<std::vector<xmath::fvec3>>* pOld, float OldFPS, bool bOldLoop, double Tb, const std::vector<std::vector<xmath::fvec3>>* pNew, float NewFPS, bool bNewLoop) noexcept
    {
        start_choice R; R.m_Time = TIn;
        if ((TIn < 0 && !bPoseMatch) || !pOld || !pNew) return R;
        float Err = -1; const float TP = PoseMatchStart(*pOld, OldFPS, bOldLoop, Tb, *pNew, NewFPS, bNewLoop, &Err);
        if (TIn >= 0) R.m_InStepError = PoseErrorAt(*pOld, OldFPS, bOldLoop, Tb, *pNew, NewFPS, bNewLoop, TIn);
        if (TP < 0) return R;
        R.m_PoseError = Err;
        if (TIn < 0 || (R.m_InStepError >= 0 && R.m_InStepError > Err + in_step_pose_margin_v)) { R.m_Time = TP; R.m_bPoseMatched = true; }
        return R;
    }
}

#endif
