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

namespace xlocomotion
{
    // The state table the game runs (Locomotion editor: the same decisions in game as in its preview). The compiler writes it into the
    // controller's files as text (xanimation::state::ToText) with one "play" line after each state: what it plays
    //   play <state id> <loop 0|1> <blend in s> <exit event: its name's CRC32, 0 none> <pose match 0|1> <clip name>
    inline constexpr const char* states_file_v = "states.txt";
    struct state_play
    {
        std::uint32_t   m_State = 0;
        std::string     m_Clip;                 // by name (empty: none)
        bool            m_bLoop = true;
        float           m_BlendIn = 0.2f;
        std::uint32_t   m_ExitEvent = 0;        // the clip event (CRC32 of its name) that opens a named exit; 0: none (a rhythm exit: its clip's end)
        bool            m_bPoseMatch = false;
    };
    inline std::string PlayLine(const state_play& P) { return std::format("play\t{}\t{}\t{}\t{}\t{}\t{}\n", P.m_State, int(P.m_bLoop), P.m_BlendIn, P.m_ExitEvent, int(P.m_bPoseMatch), P.m_Clip); }
    struct states
    {
        xanimation::state::table    m_Table;
        std::vector<state_play>     m_Play;     // one per state, in the table's order
        // false: Why says what is wrong (the line)
        bool FromText(std::string_view Text, std::string& Why)
        {
            std::vector<std::pair<int, std::string>> Extra;
            if (!xanimation::state::FromText(Text, m_Table, Why, &Extra)) return false;
            m_Play.assign(m_Table.m_States.size(), {});
            for (std::size_t i = 0; i < m_Play.size(); ++i) m_Play[i].m_State = m_Table.m_States[i].m_Id;
            for (auto& [i, L] : Extra)
            {
                const auto F = xanimation::state::TextFields(L);
                if (F[0] != "play") continue;
                state_play P; int Loop = 1, Pm = 0;
                const auto Num = [](std::string_view s, auto& V) { return std::from_chars(s.data(), s.data() + s.size(), V).ec == std::errc{}; };
                if (F.size() != 7 || !Num(F[1], P.m_State) || !Num(F[2], Loop) || !Num(F[3], P.m_BlendIn) || !Num(F[4], P.m_ExitEvent) || !Num(F[5], Pm)) { Why = "a play line: " + L; return false; }
                P.m_bLoop = Loop != 0; P.m_bPoseMatch = Pm != 0; P.m_Clip = F[6];
                if (const int s = m_Table.Find(P.m_State); s >= 0) m_Play[std::size_t(s)] = std::move(P);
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
