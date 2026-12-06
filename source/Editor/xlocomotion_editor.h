#ifndef XLOCOMOTION_EDITOR_H
#define XLOCOMOTION_EDITOR_H
#pragma once

// The Locomotion Editor (D:\LIONant\xLION_Docs design: locomotion_editor_design_2026-12-06.md, slice 1). One resource, its own window:
//   States (left): the decision table - rows are states, columns are conditions; each row says what the runtime decided for it at the
//     selected tick (failed at a cell / matched / outranked / blocked by an exit / selected / committed), never just green or red.
//   Inputs (left, below): the conditions' preview values - labelled overrides of the preview run, never written to the resource.
//   Preview (centre): the subject posed by the active state's clip (the Skin editor's preview, reused); Run / Pause / Step / Restart.
//   State (right): the selected state in words, then the resource's fields.
//   Run (bottom): the timeline of the preview run in simulation ticks - one row per state, a bar while it is active, a mark where it was
//     blocked; scrub = inspect that tick (the table shows that tick's decision); "Follow runtime" keeps the selection on the active state.
// Any subject: a door or a car is a Locomotion like a walker; nothing here is about legs.
#include "source/Tools/Editor/xeditor_descriptor_editor.h"
#include "source/Tools/Editor/xeditor_timeline.h"
#include "source/Tools/Editor/xeditor_camera_toolbar.h"
#include "plugins/xgeom_skin.plugin/source/Editor/xgeom_skin_editor_preview.h"
#include "dependencies/xstrtool/source/xstrtool.h"
#include "../xlocomotion_descriptor.h"
#include "../xlocomotion_xgpu_rsc_loader.h"
#include "../xlocomotion_xgpu_rsc_loader.cpp"        // the resource loader: compiled once, in the host's translation unit (as xragdoll's)

namespace xlocomotion_editor
{
    namespace st = xanimation::state;
    namespace tl = xeditor::timeline;
    inline constexpr double tick_dt_v = 1.0 / 30.0;              // the preview's simulation tick
    inline constexpr tl::tick tl_per_tick_v = tl::animation_ticks_per_second_v / 30;

    inline const char* OpText(st::op O) noexcept
    {
        constexpr const char* N[] = { "any", "==", "!=", ">", ">=", "<", "<=", "between", "became true", "became false" };
        return N[int(O)];
    }
    inline ImU32 StatusColor(st::row_status S) noexcept
    {
        switch (S)
        {
        case st::row_status::committed: return IM_COL32(90, 200, 120, 255);
        case st::row_status::selected:  return IM_COL32(80, 170, 110, 255);
        case st::row_status::blocked:   return IM_COL32(230, 170, 60, 255);
        case st::row_status::outranked: return IM_COL32(150, 150, 170, 255);
        case st::row_status::matched:   return IM_COL32(150, 150, 170, 255);
        default:                        return IM_COL32(140, 140, 140, 255);
        }
    }

    struct session;
    struct run_doc final : tl::document
    {
        session& m_S; explicit run_doc(session& S) : m_S(S) {}
        void          Rows(std::vector<tl::row_desc>& Out) override;
        void          PlaybackRange(tl::tick& A, tl::tick& B) override;
        std::string   SetPlaybackRange(tl::tick, tl::tick) override { return "the run's range is what was simulated"; }
        std::uint64_t Revision() override;
        std::string   Commit(const tl::plan&) override { return "a run is a record: edit the states, then run again"; }
        void          Seek(tl::tick T) override;
    };
    struct run_rows final : tl::row_type
    {
        session& m_S; explicit run_rows(session& S) : m_S(S) {}
        void Query(const tl::row_desc& R, const tl::query& Q, std::vector<tl::item>& Out) override;
    };

    // The preview run, driven from the console (tests, the AI): queries, never undoable, never dirty the resource
    struct run_cmd : xundo::query_command_base
    {
        enum class kind { input, step, trace, restart };
        session& m_S; kind m_Kind; const char* m_pHelp;
        xcmdline::parser::handle m_hA, m_hB;
        run_cmd(xundo::system& System, session& S, kind K, const char* pName, const char* pHelp) noexcept
            : query_command_base(System, pName, nullptr), m_S(S), m_Kind(K), m_pHelp(pHelp) { RegisterArguments(); }
        const char* getCommandHelp() const noexcept override { return m_pHelp; }
        void RegisterArguments() noexcept override
        {
            if (m_Kind == kind::input) { m_hA = m_Parser.addOption("Name", "The condition's name", true, 1); m_hB = m_Parser.addOption("Value", "Its preview value (a bool: 0 / 1)", true, 1); }
            if (m_Kind == kind::step)  m_hA = m_Parser.addOption("Ticks", "Simulation ticks to run (default 1)", false, 1);
        }
        std::string Query() noexcept override;
    };

    struct session : xeditor::descriptor_editor
    {
        run_cmd m_CmdInput  { m_Undo, *this, run_cmd::kind::input,   "LocoInput",   "Sets a condition's preview value. Usage: LocoInput -Name \"Move Intent\" -Value 1" };
        run_cmd m_CmdStep   { m_Undo, *this, run_cmd::kind::step,    "LocoStep",    "Pauses the run and steps it. Usage: LocoStep [-Ticks n]; returns the active state" };
        run_cmd m_CmdTrace  { m_Undo, *this, run_cmd::kind::trace,   "LocoTrace",   "The last tick's decision (JSON: every row's status, reason, exit, latch). Usage: LocoTrace" };
        run_cmd m_CmdRestart{ m_Undo, *this, run_cmd::kind::restart, "LocoRestart", "Restarts the preview run from the initial state, paused. Usage: LocoRestart" };

        // the preview (the Skin editor's runtime, reused)
        xgeom_skin_editor::preview::runtime         m_Preview;
        xgeom_skin_editor::preview::render_settings m_Settings;
        xeditor::camera_toolbar                     m_CameraToolbar;
        xrsc::geom_skin                             m_GeomRef;
        xrsc::skeleton                              m_SkeletonRef;
        xrsc::anim_package                          m_PackageRef;
        std::uint64_t                               m_Loaded[3] = {};
        std::vector<xmath::fmat4>                   m_PoseWorlds;
        std::string                                 m_PreviewNote;

        // the preview run (one evaluator: xanimation::state, the same the game will run)
        st::table                                   m_Table;
        st::runtime                                 m_RT;
        st::snapshot                                m_Snap;
        std::vector<float>                          m_Inputs;           // the preview's condition values (overrides of the run, labelled)
        std::vector<st::decision_trace>             m_Trace;            // one per tick
        std::vector<std::string>                    m_Fired;            // per tick: the clip events that fired (names unknown at runtime: hashes)
        bool                                        m_bRunning = true;
        double                                      m_Acc = 0;
        int                                         m_iInspect = -1;    // the tick inspected (-1: the latest)
        int                                         m_iSel = 0;         // the state selected for editing (authoring selection)
        bool                                        m_bFollow = false;  // follow the runtime's active state
        std::uint64_t                               m_TableRev = 1;

        // the run timeline
        run_doc                                     m_Doc{ *this };
        run_rows                                    m_Rows{ *this };
        tl::state                                   m_TL;
        tl::transport                               m_Tr;
        tl::registry                                m_Types;

        session(xresource::full_guid Guid, xresource_editor::library::guid LibraryGuid, xgpu::device* pDevice) noexcept
            : descriptor_editor("Locomotion", Guid, LibraryGuid, pDevice)
        {
            m_Document.Load();
            BindDescriptorInspector();
            m_Types[1] = &m_Rows;
            if (pDevice) (void)m_Preview.Init(*pDevice);
            AddPanel("States",  dock::left,        [this] { RenderStates(); });
            AddPanel("Inputs",  dock::left_bottom, [this] { RenderInputs(); });
            AddPanel("Preview", dock::center,      [this] { RenderPreview(); }, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            AddPanel("State",   dock::right,       [this] { RenderState(); });
            AddPanel("Run",     dock::bottom_wide, [this] { RenderRun(); });
            Restart();
        }
        ~session() override { m_Preview.Release(); }

        xlocomotion_desc::descriptor* Desc() noexcept { return m_Document.isLoaded() ? static_cast<xlocomotion_desc::descriptor*>(m_Document.m_pDescriptor.get()) : nullptr; }

        //------------------------------------------------------------------------------------
        // Edits from the editor's own buttons: one undoable snapshot edit each (the inspector's path for typed values)
        //------------------------------------------------------------------------------------
        template<typename T_FN> void Edit(const char* pLabel, T_FN&& Fn) noexcept
        {
            auto* pD = Desc(); if (!pD) return;
            xproperty::settings::context C;
            const auto Before = xproperty::ui::undo::SnapshotToString(*pD->getProperties(), pD, C);
            Fn(*pD);
            const auto After = xproperty::ui::undo::SnapshotToString(*pD->getProperties(), pD, C);
            (void)m_Undo.Execute(std::format("SnapshotEdit -Label {} -Before {} -After {}", xeditor::Quote(pLabel), xeditor::Quote(Before), xeditor::Quote(After)));
            BindDescriptorInspector();
        }
        void OnDescriptorReplaced() noexcept override { Restart(); }

        //------------------------------------------------------------------------------------
        // The run
        //------------------------------------------------------------------------------------
        void Restart() noexcept
        {
            auto* pD = Desc();
            m_Table = pD ? pD->ToTable() : st::table{};
            m_RT.Begin(m_Table); m_Snap.Init(m_Table);
            if (m_Inputs.size() != m_Table.m_Conditions.size()) { m_Inputs.clear(); for (auto& C : m_Table.m_Conditions) m_Inputs.push_back(C.m_Default); }
            m_Trace.clear(); m_Fired.clear(); m_iInspect = -1; m_Acc = 0; ++m_TableRev;
        }

        // The table changed (an edit): the run keeps its state and time; the new table applies from the next decision (a revision boundary)
        void ApplyEdits() noexcept
        {
            auto* pD = Desc(); if (!pD) return;
            m_Table = pD->ToTable();
            if (m_Inputs.size() != m_Table.m_Conditions.size()) { m_Inputs.resize(m_Table.m_Conditions.size()); for (std::size_t i = 0; i < m_Inputs.size(); ++i) m_Inputs[i] = m_Table.m_Conditions[i].m_Default; m_Snap.Init(m_Table); }
            if (m_Table.Find(m_RT.m_Active) < 0) m_RT.Begin(m_Table);
            ++m_TableRev;
        }

        xanim_package::anim_package* Package() noexcept { return m_PackageRef.empty() ? nullptr : xresource::g_Mgr.getResource(m_PackageRef); }
        int ClipOf(std::uint32_t StateId) noexcept
        {
            auto* pD = Desc(); auto* pP = Package(); if (!pD || !pP) return -1;
            for (auto& S : pD->m_States) if (S.m_Id == StateId) return S.m_Clip.empty() ? -1 : pP->findClipIndex(xstrtool::CRC32(S.m_Clip));
            return -1;
        }

        void Step() noexcept
        {
            m_Snap.m_Values = m_Inputs;
            const std::uint32_t Before = m_RT.m_Active; const double T0 = m_RT.m_TimeInState;
            m_Trace.push_back(m_RT.Decide(m_Table, m_Snap, m_Trace.size() + 1));
            m_RT.Advance(m_Table, tick_dt_v);
            // the clip's events crossed this tick (state instance time on the clip's own clock); a named exit opens on its marker
            std::string Fired;
            if (m_RT.m_Active == Before)
                if (auto* pP = Package(); pP) if (const int c = ClipOf(m_RT.m_Active); c >= 0)
                {
                    auto& Clip = pP->getClips()[c]; const double L = Clip.m_FPS > 0 ? double(Clip.m_nFrames) / Clip.m_FPS : 0;
                    const auto* pD = Desc(); const xlocomotion_desc::state* pS = nullptr; for (auto& S : pD->m_States) if (S.m_Id == m_RT.m_Active) pS = &S;
                    for (auto& E : pP->getClipEvents(c))
                    {
                        const auto Crossed = [&](double a, double b) { return E.m_Time > a && E.m_Time <= b; };
                        const double a = L > 0 && pS && pS->m_bLoop ? std::fmod(T0, L) : T0, b = a + tick_dt_v;
                        if (Crossed(a, b) || (L > 0 && b > L && Crossed(a - L, b - L)))
                        {
                            if (pS && pS->m_Exit == st::exit_kind::named && E.m_NameHash == xstrtool::CRC32(pS->m_ExitMarker)) { m_RT.Signal(m_Table, xlocomotion_desc::MarkerId(pS->m_ExitMarker)); Fired += pS->m_ExitMarker + " "; }
                            else Fired += std::format("#{:08X} ", E.m_NameHash);
                        }
                    }
                }
            m_Fired.push_back(Fired);
            m_Snap.Next();
            if (m_Trace.size() > 30 * 60) { m_Trace.erase(m_Trace.begin()); m_Fired.erase(m_Fired.begin()); if (m_iInspect > 0) --m_iInspect; }     // (one minute kept)
        }

        void Render() noexcept override
        {
            if (m_Document.isLoaded() && m_Document.m_bDirty) ApplyEdits();
            if (m_bRunning && m_iInspect < 0)
            {
                m_Acc += ImGui::GetIO().DeltaTime;
                for (int n = 0; m_Acc >= tick_dt_v && n < 8; ++n) { m_Acc -= tick_dt_v; Step(); }
            }
            if (m_bFollow && m_iInspect < 0) if (auto* pD = Desc()) for (int i = 0; i < int(pD->m_States.size()); ++i) if (pD->m_States[i].m_Id == m_RT.m_Active) m_iSel = i;
            descriptor_editor::Render();
        }

        const st::decision_trace* Shown() const noexcept
        {
            if (m_Trace.empty()) return nullptr;
            return &m_Trace[m_iInspect < 0 ? m_Trace.size() - 1 : std::min<std::size_t>(m_iInspect, m_Trace.size() - 1)];
        }
        std::string StateName(std::uint32_t Id) noexcept { if (auto* pD = Desc()) for (auto& S : pD->m_States) if (S.m_Id == Id) return S.m_Name; return "-"; }
        std::string CondName(std::uint32_t Id) noexcept { if (auto* pD = Desc()) for (auto& C : pD->m_Conditions) if (C.m_Id == Id) return C.m_Name; return "?"; }

        // What the runtime decided for a row, in words
        std::string RowWords(const xlocomotion_desc::state& S, const st::row_trace& R, const st::decision_trace& D) noexcept
        {
            if (D.m_After == S.m_Id && R.m_Status == st::row_status::failed)
                return S.m_Exit == st::exit_kind::named ? std::format("active, held until {}", S.m_ExitMarker) : std::format("active, held until its end ({:g} s)", S.m_Length);
            switch (R.m_Status)
            {
            case st::row_status::failed:    if (R.m_FailedCell >= 0 && R.m_FailedCell < int(S.m_When.size())) { auto& C = S.m_When[R.m_FailedCell]; return std::format("not: {} {} {}", CondName(C.m_Condition), OpText(C.m_Op), C.m_A); } return "not eligible";
            case st::row_status::matched:   return "matched";
            case st::row_status::outranked: return "matched, outranked";
            case st::row_status::blocked:   { const auto* pA = [&]() -> const xlocomotion_desc::state* { for (auto& X : Desc()->m_States) if (X.m_Id == D.m_Before) return &X; return nullptr; }();
                                              return pA && pA->m_Exit == st::exit_kind::named ? std::format("waiting: {} until {}", pA->m_Name, pA->m_ExitMarker) : std::format("waiting: {} until its end", pA ? pA->m_Name : "-"); }
            case st::row_status::selected:  return "active";
            case st::row_status::committed: return std::format("entered ({})", st::ReasonName(D.m_Reason));
            }
            return {};
        }

        //------------------------------------------------------------------------------------
        // Panels
        //------------------------------------------------------------------------------------
        void RenderStates() noexcept
        {
            auto* pD = Desc(); if (!pD) { ImGui::TextDisabled("Nothing loaded."); return; }
            if (ImGui::Button("+ State"))
                Edit("Add state", [](xlocomotion_desc::descriptor& D) { xlocomotion_desc::state S; S.m_Id = D.m_NextId++; S.m_Name = std::format("State {}", S.m_Id); D.m_States.push_back(S); });
            ImGui::SameLine();
            if (ImGui::Button("+ Condition"))
                Edit("Add condition", [](xlocomotion_desc::descriptor& D) { xlocomotion_desc::condition C; C.m_Id = D.m_NextId++; C.m_Name = std::format("Condition {}", C.m_Id); D.m_Conditions.push_back(C); });
            ImGui::SameLine(); ImGui::Checkbox("Follow runtime", &m_bFollow);
            const auto* pT = Shown();
            ImGui::TextDisabled(pT ? (m_iInspect < 0 ? "Live: tick %llu" : "Inspecting tick %llu (Run panel: scrub; Esc / Live to return)") : "Not run yet", pT ? (unsigned long long)pT->m_Tick : 0ull);
            if (m_iInspect >= 0) { ImGui::SameLine(); if (ImGui::SmallButton("Live")) m_iInspect = -1; }

            const int nCols = 3 + int(pD->m_Conditions.size()) + 1;
            if (!ImGui::BeginTable("##table", nCols, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit)) return;
            ImGui::TableSetupScrollFreeze(3, 1);
            ImGui::TableSetupColumn("Prio"); ImGui::TableSetupColumn("State"); ImGui::TableSetupColumn("Decision");
            for (auto& C : pD->m_Conditions) ImGui::TableSetupColumn(C.m_Unit.empty() ? C.m_Name.c_str() : std::format("{} ({})", C.m_Name, C.m_Unit).c_str());
            ImGui::TableSetupColumn("Exit");
            ImGui::TableHeadersRow();
            for (int i = 0; i < int(pD->m_States.size()); ++i)
            {
                auto& S = pD->m_States[i];
                const st::row_trace* pR = pT && i < int(pT->m_Rows.size()) && pT->m_Rows[i].m_State == S.m_Id ? &pT->m_Rows[i] : nullptr;
                ImGui::TableNextRow(); ImGui::PushID(i);
                const bool bActive = pT && pT->m_After == S.m_Id;
                if (bActive) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, IM_COL32(40, 90, 60, 160));
                ImGui::TableNextColumn(); ImGui::Text("%d", S.m_Priority);
                ImGui::TableNextColumn(); if (ImGui::Selectable(S.m_Name.c_str(), m_iSel == i, ImGuiSelectableFlags_SpanAllColumns & 0)) { m_iSel = i; m_bFollow = false; }
                ImGui::TableNextColumn();
                if (pR) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(bActive ? StatusColor(st::row_status::selected) : StatusColor(pR->m_Status)), "%s", RowWords(S, *pR, *pT).c_str());
                for (int c = 0; c < int(pD->m_Conditions.size()); ++c)
                {
                    ImGui::TableNextColumn();
                    std::string Txt; int iCell = -1;
                    for (int k = 0; k < int(S.m_When.size()); ++k) if (S.m_When[k].m_Condition == pD->m_Conditions[c].m_Id)
                    { iCell = k; auto& W = S.m_When[k]; Txt += W.m_Op == st::op::between ? std::format("{:g}..{:g} ", W.m_A, W.m_B) : W.m_Op == st::op::became_true || W.m_Op == st::op::became_false ? std::string(OpText(W.m_Op)) + " " : std::format("{} {:g} ", OpText(W.m_Op), W.m_A); }
                    const bool bFail = pR && pR->m_Status == st::row_status::failed && iCell >= 0 && pR->m_FailedCell == iCell;
                    if (bFail) ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, IM_COL32(150, 50, 45, 200));
                    ImGui::TextUnformatted(Txt.empty() ? "-" : Txt.c_str());
                    if (bFail && ImGui::IsItemHovered()) ImGui::SetTooltip("This cell did not hold at the inspected tick: %s = %g", pD->m_Conditions[c].m_Name.c_str(), pT && c < int(m_Snap.m_Values.size()) ? m_Inputs[c] : 0.0f);
                }
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(S.m_Exit == st::exit_kind::immediate ? "any time" : S.m_Exit == st::exit_kind::at_end ? std::format("after {:g} s", S.m_Length).c_str() : ("on " + S.m_ExitMarker).c_str());
                ImGui::PopID();
            }
            ImGui::EndTable();
            if (pT && pT->m_Reason == st::reason::hold_no_match) ImGui::TextColored({ 1, 0.6f, 0.3f, 1 }, "No state's cells hold: %s holds (set a Fallback, or a state for this case).", StateName(pT->m_After).c_str());
        }

        void RenderInputs() noexcept
        {
            auto* pD = Desc(); if (!pD) return;
            ImGui::TextDisabled("Preview inputs: overrides of this run only, never saved.");
            for (int c = 0; c < int(pD->m_Conditions.size()) && c < int(m_Inputs.size()); ++c)
            {
                auto& C = pD->m_Conditions[c]; ImGui::PushID(c);
                if (C.m_Type == st::cond_type::number) ImGui::SliderFloat(C.m_Name.c_str(), &m_Inputs[c], -10, 10, C.m_Unit.empty() ? "%.2f" : ("%.2f " + C.m_Unit).c_str());
                else { bool b = m_Inputs[c] != 0; if (ImGui::Checkbox(C.m_Name.c_str(), &b)) m_Inputs[c] = b ? 1.0f : 0.0f; }
                ImGui::PopID();
            }
        }

        void RenderState() noexcept
        {
            auto* pD = Desc(); if (!pD) return;
            if (m_iSel >= 0 && m_iSel < int(pD->m_States.size()))
            {
                auto& S = pD->m_States[m_iSel];
                std::string When; for (auto& C : S.m_When) When += std::format("{}{} {} {:g}", When.empty() ? "" : " and ", CondName(C.m_Condition), OpText(C.m_Op), C.m_A);
                std::string Breaks; for (auto Id : S.m_BreakLock) Breaks += (Breaks.empty() ? "" : ", ") + StateName(Id);
                ImGui::TextWrapped("%s - plays when %s (priority %d). Plays %s%s. Leaves %s%s%s.", S.m_Name.c_str(), When.empty() ? "always" : When.c_str(), S.m_Priority,
                                   S.m_Clip.empty() ? "nothing (no clip)" : S.m_Clip.c_str(), S.m_bLoop ? ", looping" : "",
                                   S.m_Exit == st::exit_kind::immediate ? "as soon as another state wins" : S.m_Exit == st::exit_kind::at_end ? std::format("after {:g} s", S.m_Length).c_str() : ("when " + S.m_ExitMarker + " fires").c_str(),
                                   Breaks.empty() ? "" : "; can be interrupted by ", Breaks.c_str());
                if (S.m_Exit == st::exit_kind::named && !S.m_Clip.empty() && Package())
                {
                    bool bHas = false; if (const int c = ClipOf(S.m_Id); c >= 0) for (auto& E : Package()->getClipEvents(c)) bHas |= E.m_NameHash == xstrtool::CRC32(S.m_ExitMarker);
                    if (!bHas) ImGui::TextColored({ 1, 0.6f, 0.3f, 1 }, "Its exit never opens: clip %s has no event named %s.", S.m_Clip.c_str(), S.m_ExitMarker.c_str());
                }
                ImGui::Separator();
            }
            m_DescriptorInspector.Show();
        }

        //------------------------------------------------------------------------------------
        // Preview: the subject posed by the active (or inspected) state's clip
        //------------------------------------------------------------------------------------
        void SyncRefs() noexcept
        {
            auto* pD = Desc(); if (!pD) return;
            const std::uint64_t Want[3] = { pD->m_Preview.m_Instance.m_Value, pD->m_Skeleton.m_Instance.m_Value, pD->m_Package.m_Instance.m_Value };
            if (Want[0] == m_Loaded[0] && Want[1] == m_Loaded[1] && Want[2] == m_Loaded[2]) return;
            m_Preview.ReleaseMaterials();
            xresource::g_Mgr.ReleaseRef(m_GeomRef); xresource::g_Mgr.ReleaseRef(m_SkeletonRef); xresource::g_Mgr.ReleaseRef(m_PackageRef);
            m_GeomRef.clear(); m_SkeletonRef.clear(); m_PackageRef.clear();
            std::copy(Want, Want + 3, m_Loaded); m_PreviewNote.clear();
            if (!Want[0]) { m_PreviewNote = "No Preview mesh: set the subject's Preview (a skin) in the State panel's fields."; return; }
            m_GeomRef.m_Instance = pD->m_Preview.m_Instance;
            auto* pGeom = xresource::g_Mgr.getResource(m_GeomRef);
            if (!pGeom) { m_GeomRef.clear(); m_PreviewNote = "The Preview skin is not compiled yet."; return; }
            if (Want[1]) m_SkeletonRef.m_Instance = pD->m_Skeleton.m_Instance;
            if (Want[2]) m_PackageRef.m_Instance = pD->m_Package.m_Instance;
            if (m_SkeletonRef.empty() || !xresource::g_Mgr.getResource(m_SkeletonRef)) { m_PreviewNote = "No Skeleton (or not compiled): the subject is shown in its bind pose."; }
            m_Preview.m_Center = pGeom->m_BBox.getCenter(); m_Preview.m_Radius = std::max(0.01f, pGeom->m_BBox.getRadius()); m_Preview.m_bReframe = true;
            m_Preview.RebuildMaterials(*pGeom);
        }

        void RenderPreview() noexcept
        {
            if (ImGui::Button(m_bRunning ? "Pause" : "Run")) { m_bRunning = !m_bRunning; m_iInspect = -1; }
            ImGui::SameLine(); if (ImGui::Button("Step")) { m_bRunning = false; m_iInspect = -1; Step(); }
            ImGui::SameLine(); if (ImGui::Button("Restart")) Restart();
            ImGui::SameLine(); ImGui::TextDisabled("| active: %s, %.2f s in it%s", StateName(m_RT.m_Active).c_str(), m_RT.m_TimeInState, m_RT.m_bExitOpen ? "" : ", exit closed");
            m_CameraToolbar.Render(ImGui::GetContentRegionAvail(), m_Preview.m_State, [this] { RenderViewportBody(); }, [](bool, float) {});
        }

        void RenderViewportBody() noexcept
        {
            SyncRefs();
            auto* pHost = xeditor::host::current(); auto* pWindow = pHost ? pHost->find<xgpu::window>() : nullptr;
            const ImVec2 Avail = ImGui::GetContentRegionAvail(), Min = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddRectFilled(Min, ImVec2(Min.x + Avail.x, Min.y + Avail.y), IM_COL32(115, 115, 115, 255));
            ImGui::InvisibleButton("##LocoViewport", Avail, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
            xeditor::PreviewGestures();
            m_Preview.HandleInput();
            auto* pGeom = m_GeomRef.empty() ? nullptr : xresource::g_Mgr.getResource(m_GeomRef);
            if (!m_Preview.m_bReady || !pWindow || !pGeom) { ImGui::SetCursorScreenPos({ Min.x + 8, Min.y + 8 }); ImGui::TextWrapped("%s", !m_Preview.m_bReady || !pWindow ? "The 3D view needs a GPU device." : m_PreviewNote.c_str()); return; }
            auto* pSkeleton = m_SkeletonRef.empty() ? nullptr : xresource::g_Mgr.getResource(m_SkeletonRef);
            auto Pose = xgeom_skin_editor::preview::pose_type::BIND_POSE;
            if (pSkeleton)
            {
                // the pose: the shown state's clip at its state time (live: the runtime's; inspecting: that tick's)
                const auto* pT = Shown(); const std::uint32_t Active = m_iInspect >= 0 && pT ? pT->m_After : m_RT.m_Active;
                double T = m_RT.m_TimeInState;
                if (m_iInspect >= 0 && pT) { T = 0; for (int k = m_iInspect; k >= 0 && m_Trace[k].m_After == Active; --k) { T += tick_dt_v; if (m_Trace[k].m_Before != Active) break; } }
                auto* pP = Package(); const int c = ClipOf(Active);
                if (pP && c >= 0 && pP->m_nBones == pSkeleton->getBones().size())
                {
                    auto& Clip = pP->getClips()[c]; const double L = Clip.m_FPS > 0 ? double(Clip.m_nFrames) / Clip.m_FPS : 0;
                    bool bLoop = true; if (auto* pD = Desc()) for (auto& S : pD->m_States) if (S.m_Id == Active) bLoop = S.m_bLoop;
                    const float Time = float(L > 0 ? (bLoop ? std::fmod(T, L) : std::min(T, L)) : 0);
                    xgpu::tools::editors::ComputeAnimatedBoneWorlds(*pSkeleton, *pP, c, Time, m_PoseWorlds);
                    Pose = xgeom_skin_editor::preview::pose_type::ANIMATION_POSE;
                }
                else xgpu::tools::editors::ComputeRestBoneWorlds(*pSkeleton, m_PoseWorlds);
                m_Preview.UpdateView(Min, Avail.x, Avail.y);
                m_Preview.UploadBones(*pSkeleton, m_PoseWorlds, Pose);
            }
            else m_Preview.UpdateView(Min, Avail.x, Avail.y);
            m_Preview.RenderShadow(*pWindow, *pGeom, m_Settings);
            m_Preview.Render(*pWindow, *pGeom, m_Settings, Avail.x, Avail.y);
            ImGui::PushClipRect(Min, ImVec2(Min.x + Avail.x, Min.y + Avail.y), true);
            xgpu::tools::imgui::AddCustomRenderCallback([this](xgpu::cmd_buffer& CmdBuffer, const ImVec2&, const ImVec2&) { if (m_bOpen) m_Preview.m_Renderer.Blit(CmdBuffer, m_Preview.m_RenderView); });
            ImGui::PopClipRect();
            m_Preview.DrawOverlay();
            if (!m_PreviewNote.empty()) { ImGui::SetCursorScreenPos({ Min.x + 8, Min.y + 8 }); ImGui::TextColored({ 1, 0.8f, 0.4f, 1 }, "%s", m_PreviewNote.c_str()); }
        }

        //------------------------------------------------------------------------------------
        // Run: the timeline of the preview run (simulation ticks), and the inspected tick's decision in words
        //------------------------------------------------------------------------------------
        void RenderRun() noexcept
        {
            if (ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape)) m_iInspect = -1;
            const float H = std::max(80.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 2);
            m_TL.m_HeaderWidth = 150; m_Tr.m_Time = (m_iInspect < 0 ? tl::tick(m_Trace.size()) : tl::tick(m_iInspect + 1)) * tl_per_tick_v;
            (void)tl::Draw(m_TL, m_Tr, m_Doc, m_Types, ImVec2(0, H));
            if (const auto* pT = Shown())
            {
                const int i = m_iInspect < 0 ? int(m_Trace.size()) - 1 : m_iInspect;
                ImGui::TextWrapped("Tick %llu: %s -> %s (%s)%s%s%s", (unsigned long long)pT->m_Tick, StateName(pT->m_Before).c_str(), StateName(pT->m_After).c_str(), st::ReasonName(pT->m_Reason),
                                   pT->m_Latched ? std::format(", latched: {}", StateName(pT->m_Latched)).c_str() : "", i >= 0 && i < int(m_Fired.size()) && !m_Fired[i].empty() ? ". Events: " : "", i >= 0 && i < int(m_Fired.size()) ? m_Fired[i].c_str() : "");
            }
        }
    };

    inline std::string run_cmd::Query() noexcept
    {
        using xeditor::cmd_util::GetArg;
        auto* pD = m_S.Desc(); if (!pD) return "nothing loaded";
        std::string A, B;
        switch (m_Kind)
        {
        case kind::input:
        {
            GetArg(m_Parser, m_hA, A); GetArg(m_Parser, m_hB, B);
            const int i = [&] { for (int c = 0; c < int(pD->m_Conditions.size()); ++c) if (pD->m_Conditions[c].m_Name == A) return c; return -1; }();
            if (i < 0 || i >= int(m_S.m_Inputs.size())) return "LocoInput: no condition named " + A;
            m_S.m_Inputs[i] = float(std::atof(B.c_str()));
            return std::format("{} = {:g}", A, m_S.m_Inputs[i]);
        }
        case kind::step:
        {
            const int n = GetArg(m_Parser, m_hA, A) ? std::max(1, std::atoi(A.c_str())) : 1;
            m_S.m_bRunning = false; m_S.m_iInspect = -1;
            for (int k = 0; k < n; ++k) m_S.Step();
            return std::format("tick {}: {} ({:.2f} s, exit {})", m_S.m_Trace.size(), m_S.StateName(m_S.m_RT.m_Active), m_S.m_RT.m_TimeInState, m_S.m_RT.m_bExitOpen ? "open" : "closed");
        }
        case kind::trace:   return m_S.m_Trace.empty() ? "{}" : st::DecisionTraceJson(m_S.m_Table, m_S.m_Trace.back());
        case kind::restart: m_S.Restart(); m_S.m_bRunning = false; return "restarted: " + m_S.StateName(m_S.m_RT.m_Active);
        }
        return {};
    }

    inline void run_doc::Rows(std::vector<tl::row_desc>& Out)
    {
        if (auto* pD = m_S.Desc())
            for (int i = 0; i < int(pD->m_States.size()); ++i) { tl::row_desc R; R.m_Id = std::uint64_t(i) + 1; R.m_Type = 1; R.m_Name = pD->m_States[i].m_Name; R.m_bToggles = false; R.m_Color = IM_COL32(86, 132, 210, 255); Out.push_back(R); }
    }
    inline void run_doc::PlaybackRange(tl::tick& A, tl::tick& B) { A = 0; B = std::max<tl::tick>(tl_per_tick_v * 30, tl::tick(m_S.m_Trace.size()) * tl_per_tick_v); }
    inline std::uint64_t run_doc::Revision() { return m_S.m_TableRev * 1000003 + m_S.m_Trace.size(); }
    inline void run_doc::Seek(tl::tick T) { m_S.m_bRunning = false; m_S.m_iInspect = int(std::clamp<tl::tick>(T / tl_per_tick_v - 1, 0, std::max<tl::tick>(0, tl::tick(m_S.m_Trace.size()) - 1))); }
    inline void run_rows::Query(const tl::row_desc& R, const tl::query&, std::vector<tl::item>& Out)
    {
        auto* pD = m_S.Desc(); if (!pD) return;
        const int iState = int(R.m_Id) - 1; if (iState < 0 || iState >= int(pD->m_States.size())) return;
        const std::uint32_t Id = pD->m_States[iState].m_Id;
        std::uint64_t n = 0;
        for (int k = 0; k < int(m_S.m_Trace.size()); )     // a bar while active; a mark where it was blocked
        {
            const auto& D = m_S.m_Trace[k];
            if (D.m_After == Id)
            {
                int e = k; while (e + 1 < int(m_S.m_Trace.size()) && m_S.m_Trace[e + 1].m_After == Id) ++e;
                tl::item I; I.m_Ref = { R.m_Id, ++n }; I.m_Kind = tl::item_kind::interval; I.m_Seg = { tl::tick(k) * tl_per_tick_v, tl::tick(e + 1) * tl_per_tick_v }; I.m_Label = pD->m_States[iState].m_Name; Out.push_back(I);
                k = e + 1; continue;
            }
            if (iState < int(D.m_Rows.size()) && D.m_Rows[iState].m_Status == st::row_status::blocked)
            { tl::item I; I.m_Ref = { R.m_Id, ++n }; I.m_Kind = tl::item_kind::key; I.m_Seg = { tl::tick(k) * tl_per_tick_v, tl::tick(k) * tl_per_tick_v }; I.m_Color = IM_COL32(230, 170, 60, 255); Out.push_back(I); }
            ++k;
        }
    }

    inline const xeditor::auto_register_resource_editor g_Registration
    { xrsc::locomotion_controller_type_guid_v
    , [](xresource::full_guid Guid, xresource_editor::library::guid LibraryGuid, xgpu::device* pDevice) -> std::unique_ptr<xeditor::resource_editor>
      { return std::make_unique<session>(Guid, LibraryGuid, pDevice); }
    };
}

#endif
