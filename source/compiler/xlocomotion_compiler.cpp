#include "xlocomotion_compiler.h"

#include "../xlocomotion_descriptor.h"
#include "../xlocomotion.h"
#include "plugins/xragdoll.plugin/source/xragdoll.h"
#include "dependencies/xAnimation/source/adapters/xanimation_clip_tracker.h"
#include "plugins/xanim_package.plugin/source/xanim_package_descriptor.h"
#include "dependencies/xstrtool/source/xstrtool.h"

#include "dependencies/xproperty/source/xcore/my_properties.cpp"
#include "dependencies/xmath/source/bridge/xmath_to_xproperty.h"

#include <filesystem>
#include <format>

namespace xlocomotion_compiler
{
    struct implementation : xlocomotion_compiler::instance
    {
        std::wstring CompiledPath(const wchar_t* pType, std::uint64_t Instance) const
        {
            return std::format(L"{}/WINDOWS/{}/{:02X}/{:02X}/{:X}", m_ProjectPaths.m_ResourcesPlatforms, pType, Instance & 0xff, (Instance >> 8) & 0xff, Instance);
        }

        xerr onCompile(void) noexcept override
        {
            displayProgressBar("Loading Descriptor", 0);
            {
                xproperty::settings::context    Context{};
                auto                            DescriptorFileName = std::format(L"{}/{}/Descriptor.txt", m_ProjectPaths.m_Project, m_InputSrcDescriptorPath);
                if (auto Err = m_Descriptor.Serialize(true, DescriptorFileName, Context); Err)
                    return Err;
            }
            {
                std::vector<std::string> Errors;
                m_Descriptor.Validate(Errors);
                if (not Errors.empty())
                {
                    for (auto& E : Errors) LogMessage(xresource_pipeline::msg_type::ERROR, std::move(E));
                    return xerr::create_f<state, "Validation Errors">();
                }
            }
            displayProgressBar("Loading Descriptor", 1);

            // the state table as the game runs it (states.txt, xlocomotion::states): the decision table + per state what plays
            std::vector<std::pair<std::string, std::string>> Files;
            if (!m_Descriptor.m_States.empty())
            {
                std::string Txt;
                if (auto Err = StatesText(Txt); Err) return Err;
                Files.push_back({ xlocomotion::states_file_v, std::move(Txt) });
            }

            // no trained controller (a Locomotion of states only: a door, a car, a walker on clips)
            if (m_Descriptor.m_Bundle.empty())
            {
                Pack(Files, 0);
                for (auto& T : m_Target)
                {
                    if (!T.m_bValid) continue;
                    xserializer::stream Serializer;
                    if (auto Err = Serializer.Save(T.m_DataPath, m_Final, xserializer::compression_level::FAST); Err) return xerr::create_f<state, "Failed to save the compiled controller">(Err);
                }
                return {};
            }

            // the body it was trained on: the compiled Ragdoll's driven (spherical) joints
            m_Dependencies.m_Resources.push_back({ m_Descriptor.m_Ragdoll.m_Instance, xrsc::ragdoll_type_guid_v });
            std::uint32_t nDriven = 0;
            {
                xserializer::stream Stream; xragdoll::ragdoll* pRagdoll = nullptr;
                if (auto Err = Stream.Load(CompiledPath(L"Ragdoll", m_Descriptor.m_Ragdoll.m_Instance.m_Value), pRagdoll); Err)
                {
                    LogMessage(xresource_pipeline::msg_type::ERROR, "Could not load the compiled Ragdoll - has it been compiled yet?");
                    return xerr::create_f<state, "No ragdoll">(Err);
                }
                for (std::uint32_t j = 0; j < pRagdoll->m_nJoints; ++j) nDriven += pRagdoll->m_pJoints[j].m_Type == 3;      // (xanimation::solver_joint_type::SPHERICAL)
                xserializer::default_memory_handler_v.Free(xserializer::mem_type{ .m_bUnique = true }, pRagdoll);
            }

            // the bundle: every file read, the student parsed (sizes) and checked against the body
            displayProgressBar("Reading the bundle", 0);
            const auto Dir = std::filesystem::path(m_ProjectPaths.m_Project) / m_Descriptor.m_Bundle;
            // the kind (xlocomotion::controller::Kind): student.bin = a pose student, policy.bin = a clip tracker
            const bool bTracker = !std::filesystem::exists(Dir / "student.bin") && std::filesystem::exists(Dir / "policy.bin");
            auto Take = [&](const auto& Names) { for (const char* pName : Names)
            {
                std::string B;
                if (!xanimation::policy_body::ReadFile((Dir / pName).string(), B)) continue;
                m_Dependencies.m_Assets.push_back((std::filesystem::path(m_Descriptor.m_Bundle) / pName).wstring());
                Files.push_back({ pName, std::move(B) });
            } };
            if (bTracker) Take(xanimation::clip_tracker::bundle_files_v); else Take(xanimation::pose_student::bundle_files_v);
            auto Reader = [&](const char* pName, std::string& Out) { for (auto& [N, B] : Files) if (N == pName) { Out = B; return true; } return false; };
            xanimation::pose_student S; xanimation::clip_tracker T; std::string Why;
            if (!(bTracker ? T.LoadFrom(Reader, Why) : S.LoadFrom(Reader, Why)))
            {
                LogMessage(xresource_pipeline::msg_type::ERROR, std::format("The bundle in {} is incomplete or malformed: {}", Dir.string(), Why));
                return xerr::create_f<state, "Bad bundle">();
            }
            std::array<float, 7> G{};
            if (!(bTracker ? T.Gains(0, G) : S.Gains(0, G))) { LogMessage(xresource_pipeline::msg_type::ERROR, "The bundle has no gains.txt: the drives it was trained with are needed in Play"); return xerr::create_f<state, "No gains">(); }
            const std::size_t nBundle = bTracker ? [&] { std::size_t n = 0; while (T.Gains(n, G)) ++n; return n; }() : S.StanceSize();
            if (std::uint32_t(nBundle) != nDriven)
            {
                LogMessage(xresource_pipeline::msg_type::ERROR, std::format("The bundle drives {} joints, the Ragdoll has {} driven (spherical) joints: it was trained on another body", nBundle, nDriven));
                return xerr::create_f<state, "Body mismatch">();
            }
            LogMessage(xresource_pipeline::msg_type::INFO, std::format("{}: {} driven joints, {} files, contract v{}", bTracker ? "clip tracker" : "pose student", nDriven, Files.size(), xlocomotion::controller::contract_version_v));
            displayProgressBar("Reading the bundle", 1);

            Pack(Files, nDriven);

            for (auto& T : m_Target)
            {
                if (!T.m_bValid) continue;
                xserializer::stream Serializer;
                if (auto Err = Serializer.Save(T.m_DataPath, m_Final
                    , m_OptimizationType == optimization_type::O0 ? xserializer::compression_level::FAST : m_OptimizationType == optimization_type::O1 ? xserializer::compression_level::MEDIUM : xserializer::compression_level::HIGH); Err)
                    return xerr::create_f<state, "Failed to save the compiled controller">(Err);
            }
            return {};
        }

        void Pack(const std::vector<std::pair<std::string, std::string>>& Files, std::uint32_t nDriven)
        {
            m_Final.Kill();
            m_Final.m_nFiles = std::uint32_t(Files.size()); m_Final.m_pFiles = new xlocomotion::file[std::max<std::size_t>(1, Files.size())];
            for (auto& [N, B] : Files) m_Final.m_nData += std::uint32_t(B.size());
            m_Final.m_pData = new std::uint8_t[std::max<std::uint32_t>(1, m_Final.m_nData)];
            std::uint32_t At = 0;
            for (std::uint32_t i = 0; i < m_Final.m_nFiles; ++i)
            {
                auto& F = m_Final.m_pFiles[i]; F = {}; std::strncpy(F.m_Name, Files[i].first.c_str(), sizeof(F.m_Name) - 1);
                F.m_iData = At; F.m_nData = std::uint32_t(Files[i].second.size()); std::memcpy(m_Final.m_pData + At, Files[i].second.data(), F.m_nData); At += F.m_nData;
            }
            m_Final.m_Contract = xlocomotion::controller::contract_version_v; m_Final.m_nDriven = nDriven; m_Final.m_RagdollInstance = m_Descriptor.m_Ragdoll.m_Instance.m_Value;
        }

        // The table as text + a "play" line per state (xlocomotion::states): its clip BY NAME (the compiled package keeps names' hashes; the
        // descriptor's clips are found by their stable id in the package's descriptor), and the clip event that opens a named exit
        xerr StatesText(std::string& Out)
        {
            std::vector<std::pair<std::uint64_t, std::string>> Clips;
            if (const std::uint64_t Key = m_Descriptor.m_Package.m_Instance.m_Value; Key)
            {
                xanim_package_desc::descriptor PD; xproperty::settings::context C{};
                const auto Rel = std::format(L"Descriptors/AnimPackage/{:02X}/{:02X}/{:X}.desc/Descriptor.txt", Key & 0xff, (Key >> 8) & 0xff, Key);
                if (PD.Serialize(true, std::format(L"{}/{}", m_ProjectPaths.m_Project, Rel), C))
                    LogMessage(xresource_pipeline::msg_type::WARNING, "The animation package's descriptor could not be read: the states play no clip in game");
                else
                {
                    m_Dependencies.m_Assets.push_back(Rel);     // (a clip renamed there: compiled again)
                    for (auto& S : PD.m_ImportSources) for (auto& Clip : S.m_Clips) if (!Clip.m_bDelete) Clips.push_back({ xanim_package_desc::ClipId(S, Clip), Clip.m_Name });
                }
            }
            const auto Table = m_Descriptor.ToTable();
            const auto ClipName = [&](std::uint64_t C, const std::string& State) { std::string N; for (auto& [Id, Nm] : Clips) if (Id == C) N = Nm;
                if (C && N.empty()) LogMessage(xresource_pipeline::msg_type::WARNING, std::format("State '{}': a clip is not in the package (deleted?): it plays nothing in game", State));
                return N; };
            Out = xanimation::state::ToText(Table, [&](std::uint32_t Id) -> std::string
            {
                const int i = m_Descriptor.FindState(Id); if (i < 0) return {};
                const auto& S = m_Descriptor.m_States[std::size_t(i)];
                const std::uint32_t ExitEvent = S.m_Exit == xanimation::state::exit_kind::named && !S.m_ExitRhythm && !S.m_ExitMarker.empty() ? xstrtool::CRC32(S.m_ExitMarker) : 0;
                // a rhythm channel by its bone (the game bakes the channel over the clips itself, as the editor does)
                const auto Bone = [&](std::uint32_t Id) -> std::string
                {
                    for (auto& R : m_Descriptor.m_Rhythms) if (R.m_Id == Id) { if (R.m_Bone.empty()) LogMessage(xresource_pipeline::msg_type::WARNING, std::format("State '{}': the rhythm channel '{}' names no bone", S.m_Name, R.m_Name)); return R.m_Bone; }
                    LogMessage(xresource_pipeline::msg_type::WARNING, std::format("State '{}': a rhythm channel the subject no longer has", S.m_Name)); return {};
                };
                xlocomotion::state_play P{ S.m_Id, S.m_Pose == xlocomotion_desc::pose_kind::clip ? ClipName(S.m_Clip, S.m_Name) : std::string{}, S.m_bLoop, S.m_BlendIn, ExitEvent, S.m_StartInStep == xlocomotion_desc::start_pose_match_v };
                if (S.m_StartInStep && S.m_StartInStep != xlocomotion_desc::start_pose_match_v) P.m_InStepBone = Bone(S.m_StartInStep);
                if (S.m_Exit == xanimation::state::exit_kind::named && S.m_ExitRhythm) P.m_ExitBone = Bone(S.m_ExitRhythm);
                if (S.m_Pose == xlocomotion_desc::pose_kind::blend_space)
                {
                    P.m_AxisX = m_Descriptor.FindInput(S.m_AxisX); P.m_AxisY = m_Descriptor.FindInput(S.m_AxisY); P.m_AxisSmoothing = S.m_AxisSmoothing;
                    for (auto& B : S.m_Points) P.m_Points.push_back({ B.m_X, S.m_AxisY ? B.m_Y : 0.0f, ClipName(B.m_Clip, S.m_Name) });
                }
                return xlocomotion::PlayLine(P);
            });
            return {};
        }

        implementation() { m_Final.Initialize(); }
        ~implementation() { m_Final.Kill(); }

        xlocomotion_desc::descriptor    m_Descriptor;
        xlocomotion::controller         m_Final;
    };

    std::unique_ptr<instance> instance::Create(void)
    {
        return std::make_unique<implementation>();
    }
}
