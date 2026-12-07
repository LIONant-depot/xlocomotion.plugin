#ifndef XLOCOMOTION_RUNTIME_H
#define XLOCOMOTION_RUNTIME_H
#pragma once

// The compiled Locomotion Controller (Locomotion Editor design: "a learned follower: weights + contract version + body-profile hash; a compiled,
// versioned RESOURCE"). Two kinds (Kind()): a POSE STUDENT steering a frozen skill base (xanimation::pose_student) or a CLIP TRACKER following an animation (xanimation::clip_tracker). Its files are kept as the trainer
// wrote them (student.bin, prior.bin, dec.bin, policy.json, stance.txt, gains.txt) and read by pose_student::LoadFrom; the body it was trained on
// is named (the Ragdoll resource) with its driven-joint count, checked when compiled and again when bound at run time.
#include "dependencies/xserializer/source/xserializer.h"
#include "dependencies/xAnimation/source/state/xanimation_state_table.h"
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace xlocomotion
{
    // The state table the game runs (Locomotion editor: the same decisions in game as in its preview). The compiler writes it into the
    // controller's files as text (xanimation::state::ToText) with one "play" line after each state: what it plays
    //   play  <state id> <loop 0|1> <blend in s> <exit event: its name's CRC32, 0 none> <pose match 0|1> <clip name>
    //   space <state id> <X input index> <Y input index, -1: a line>      (a blend space: its clips follow as points)
    //   point <state id> <x> <y> <clip name>
    //   instep   <state id> <bone>  (Start in step: the clip starts at the phase the previous clip had on that rhythm channel's bone)
    //   exitstep <state id> <bone>  (a named exit opens at that channel's touch-down on the state's clip)
    //   exitstep <state id> <bone>  (a named exit at that channel's touch-down)
    // The table nests sub-states (xanimation::state "sub" / "end"); a sub-state's play line names no clip (its active child plays).
    inline constexpr const char* states_file_v = "states.txt";

    // The state events of a switch from path Before to path After (R233, R239), a line each as the Locomotion component publishes them:
    // the left levels exit, deepest first, then the entered ones enter, outermost first ("" Before: every level enters)
    inline std::string StateEvents(std::string_view Before, std::string_view After)
    {
        const auto Split = [](std::string_view P) { std::vector<std::string_view> V; for (std::size_t a = 0; !P.empty() && a <= P.size();) { auto b = P.find('/', a); if (b == std::string_view::npos) b = P.size(); V.push_back(P.substr(0, b)); a = b + 1; } return V; };
        const auto B = Split(Before), F = Split(After);
        std::size_t c = 0; while (c < B.size() && c < F.size() && B[c] == F[c]) ++c;
        std::string E;
        for (std::size_t k = B.size(); k-- > c;) { E += "Exit "; E += B[k]; E += '\n'; }
        for (std::size_t k = c; k < F.size(); ++k) { E += "Enter "; E += F[k]; E += '\n'; }
        return E;
    }
    struct space_point { float m_X = 0, m_Y = 0; std::string m_Clip; };
    struct state_play
    {
        std::uint32_t   m_State = 0;
        std::string     m_Clip;                 // by name (empty: none)
        bool            m_bLoop = true;
        float           m_BlendIn = 0.2f;
        std::uint32_t   m_ExitEvent = 0;        // the clip event (CRC32 of its name) that opens a named exit; 0: none (a rhythm exit: its clip's end)
        bool            m_bPoseMatch = false;
        int             m_AxisX = -1, m_AxisY = -1;     // a blend space's inputs (indices into the table's inputs); X -1: not a blend space
        float           m_AxisSmoothing = 0;            // seconds its sample takes to follow the inputs (xanimation::blend_space::smoother)
        std::vector<space_point> m_Points;
        std::string     m_InStepBone, m_ExitBone;   // rhythm channels by their bone (empty: none)
    };
    inline std::string PlayLine(const state_play& P)
    {
        std::string S = std::format("play\t{}\t{}\t{}\t{}\t{}\t{}\n", P.m_State, int(P.m_bLoop), P.m_BlendIn, P.m_ExitEvent, int(P.m_bPoseMatch), P.m_Clip);
        if (P.m_AxisX >= 0) S += std::format("space\t{}\t{}\t{}\t{}\n", P.m_State, P.m_AxisX, P.m_AxisY, P.m_AxisSmoothing);
        for (auto& Pt : P.m_Points) S += std::format("point\t{}\t{}\t{}\t{}\n", P.m_State, Pt.m_X, Pt.m_Y, Pt.m_Clip);
        if (!P.m_InStepBone.empty()) S += std::format("instep\t{}\t{}\n", P.m_State, P.m_InStepBone);
        if (!P.m_ExitBone.empty())   S += std::format("exitstep\t{}\t{}\n", P.m_State, P.m_ExitBone);
        return S;
    }
    struct states
    {
        xanimation::state::table    m_Table;
        std::vector<state_play>     m_Play;     // one per state of every level (Play(id) finds it)
        const state_play* Play(std::uint32_t Id) const noexcept { for (auto& P : m_Play) if (P.m_State == Id) return &P; return nullptr; }
        // false: Why says what is wrong (the line)
        bool FromText(std::string_view Text, std::string& Why)
        {
            std::vector<std::pair<std::uint32_t, std::string>> Extra;
            if (!xanimation::state::FromText(Text, m_Table, Why, &Extra)) return false;
            m_Play.clear();
            const auto Num = [](std::string_view s, auto& V) { return std::from_chars(s.data(), s.data() + s.size(), V).ec == std::errc{}; };
            const auto At = [&](std::uint32_t Id) -> state_play& { for (auto& P : m_Play) if (P.m_State == Id) return P; auto& P = m_Play.emplace_back(); P.m_State = Id; return P; };
            for (auto& [i, L] : Extra)
            {
                const auto F = xanimation::state::TextFields(L); std::uint32_t Id = 0;
                if (F[0] == "play")
                {
                    state_play P; int Loop = 1, Pm = 0;
                    if (F.size() != 7 || !Num(F[1], P.m_State) || !Num(F[2], Loop) || !Num(F[3], P.m_BlendIn) || !Num(F[4], P.m_ExitEvent) || !Num(F[5], Pm)) { Why = "a play line: " + L; return false; }
                    auto& Q = At(P.m_State); Q.m_bLoop = Loop != 0; Q.m_bPoseMatch = Pm != 0; Q.m_Clip = F[6]; Q.m_BlendIn = P.m_BlendIn; Q.m_ExitEvent = P.m_ExitEvent;
                }
                else if (F[0] == "space")
                {
                    int x = -1, y = -1; float Sm = 0;     // (a 5th field: the axis smoothing; older files have none)
                    if (F.size() < 4 || F.size() > 5 || !Num(F[1], Id) || !Num(F[2], x) || !Num(F[3], y) || (F.size() == 5 && !Num(F[4], Sm)) || x < 0 || x >= int(m_Table.m_Inputs.size()) || y >= int(m_Table.m_Inputs.size())) { Why = "a space line: " + L; return false; }
                    auto& Q = At(Id); Q.m_AxisX = x; Q.m_AxisY = y; Q.m_AxisSmoothing = Sm;
                }
                else if (F[0] == "point")
                {
                    space_point Pt;
                    if (F.size() != 5 || !Num(F[1], Id) || !Num(F[2], Pt.m_X) || !Num(F[3], Pt.m_Y)) { Why = "a point line: " + L; return false; }
                    Pt.m_Clip = F[4]; At(Id).m_Points.push_back(std::move(Pt));
                }
                else if (F[0] == "instep" || F[0] == "exitstep")
                {
                    if (F.size() != 3 || !Num(F[1], Id) || F[2].empty()) { Why = "a rhythm line: " + L; return false; }
                    (F[0] == "instep" ? At(Id).m_InStepBone : At(Id).m_ExitBone) = F[2];
                }
            }
            return true;
        }
    };

    struct file
    {
        char            m_Name[32]  = {};
        std::uint32_t   m_iData     = 0, m_nData = 0;       // bytes in controller::m_pData
    };

    struct controller
    {
        inline static constexpr auto xserializer_version_v = 1;
        inline static constexpr std::uint32_t contract_version_v = 4;    // the observation / action contract (v0.4: spherical joints driven, toes on limits)

        inline          controller  (void) noexcept = default;
        inline          controller  (xserializer::stream&) noexcept {}
        inline void     Initialize  (void) noexcept { std::memset(this, 0, sizeof(*this)); }
        inline void     Kill        (void) noexcept { delete[] m_pFiles; delete[] m_pData; Initialize(); }

        // the file's bytes (false: none of that name)
        bool Read(const char* pName, std::string& Out) const noexcept
        {
            for (std::uint32_t i = 0; i < m_nFiles; ++i)
                if (std::strncmp(m_pFiles[i].m_Name, pName, sizeof(file::m_Name)) == 0) { Out.assign(reinterpret_cast<const char*>(m_pData) + m_pFiles[i].m_iData, m_pFiles[i].m_nData); return true; }
            return false;
        }

        // the kind, from its files: a pose student (student.bin, xanimation::pose_student) or a clip tracker (policy.bin, xanimation::clip_tracker)
        enum class kind { POSE_STUDENT, CLIP_TRACKER };
        kind Kind() const noexcept { std::string B; return Read("student.bin", B) ? kind::POSE_STUDENT : kind::CLIP_TRACKER; }
        bool Learned() const noexcept { std::string B; return Read("student.bin", B) || Read("policy.bin", B); }     // (false: states only)

        file*           m_pFiles        {nullptr};
        std::uint8_t*   m_pData         {nullptr};
        std::uint32_t   m_nFiles = 0, m_nData = 0;
        std::uint32_t   m_Contract      = 0;
        std::uint32_t   m_nDriven       = 0;        // driven (spherical) joints of the body it was trained on
        std::uint64_t   m_RagdollInstance = 0;      // the Ragdoll resource of that body
    };
}

namespace xserializer::io_functions
{
    template<> inline xerr SerializeIO<xlocomotion::file>(xserializer::stream& S, const xlocomotion::file& V) noexcept
    {
        xerr Err; false || (Err = S.Serialize(V.m_Name)) || (Err = S.Serialize(V.m_iData)) || (Err = S.Serialize(V.m_nData)); return Err;
    }
    template<> inline xerr SerializeIO<xlocomotion::controller>(xserializer::stream& S, const xlocomotion::controller& C) noexcept
    {
        xerr Err;
        false
            || (Err = S.Serialize(C.m_nFiles)) || (Err = S.Serialize(C.m_pFiles, C.m_nFiles))
            || (Err = S.Serialize(C.m_nData))  || (Err = S.Serialize(C.m_pData, C.m_nData))
            || (Err = S.Serialize(C.m_Contract)) || (Err = S.Serialize(C.m_nDriven)) || (Err = S.Serialize(C.m_RagdollInstance))
            ;
        return Err;
    }
}

#endif
