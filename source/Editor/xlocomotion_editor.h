#ifndef XLOCOMOTION_EDITOR_H
#define XLOCOMOTION_EDITOR_H
#pragma once

// The Locomotion Editor (D:\LIONant\xLION_Docs design: locomotion_editor_design_2026-12-06.md, "Layout v2", R231: local and in context).
// One resource, its own window; a person edits a thing where it is shown, one place per job:
//   Conditions (left): rows are states, the top row wins; columns: the state's name, Exit, one per input. A condition cell is green
//     while true, red while false; the winning row is green. Click a cell: blue outline, its operator and value edited in the cell.
//     Right-click a row or a header for add / duplicate / delete; drag a label to reorder; "+" adds an input, the last row a state.
//   Input Watch (left, below): every input; Override off = the script's value, on = the user's (this preview only, never saved).
//   Preview (centre): the Level Editor's transport (Play / Pause / Step + speed). Stopped: the selected state's clip; running: the
//     active state's.
//   Descriptor (right): the subject (skeleton, preview mesh, package, physics). Local Props (right, below): the selection's own fields.
//   Debug (bottom): the run's history, read-only; scrub = the table shows that tick.
// The selected state is the centre of the editor. Any subject: a door or a car is a Locomotion like a walker.
#include "source/Tools/Editor/xeditor_descriptor_editor.h"
#include "source/Tools/Editor/xeditor_timeline.h"
#include "source/Tools/Editor/xeditor_camera_toolbar.h"
#include "source/Tools/Editor/xeditor_play_transport.h"
#include "dependencies/xLIONCore/src/game/xlioncore_game.h"                 // game_time::kScaleSteps: the speeds the Level editor offers
#include "plugins/xgeom_skin.plugin/source/Editor/xgeom_skin_editor_preview.h"
#include "dependencies/xstrtool/source/xstrtool.h"
#include "plugins/xanim_package.plugin/source/xanim_package_descriptor.h"    // the package's clips (names and stable ids) for the clip picker
#include "dependencies/xAnimation/source/blend/xanimation_inertialize.h"
#include "dependencies/xAnimation/source/motion/xanimation_rhythm.h"
#include "dependencies/xAnimation/source/motion/xanimation_pose_match.h"
#include "source/Tools/Editor/xeditor_bone_field.h"
#include <map>
#include "../xlocomotion_descriptor.h"
#include "../xlocomotion_xgpu_rsc_loader.h"
#include "../xlocomotion_xgpu_rsc_loader.cpp"        // the resource loader: compiled once, in the host's translation unit (as xragdoll's)

namespace xlocomotion_editor
{
    namespace st = xanimation::state;
    namespace tl = xeditor::timeline;
    namespace ld = xlocomotion_desc;
    inline constexpr double tick_dt_v = 1.0 / 30.0;              // the preview's simulation tick
    inline constexpr tl::tick tl_per_tick_v = tl::animation_ticks_per_second_v / 30;
    inline constexpr ImU32 green_v = IM_COL32(50, 130, 70, 255), red_v = IM_COL32(140, 45, 40, 255), blue_v = IM_COL32(70, 150, 255, 255), blue_faded_v = IM_COL32(70, 150, 255, 110);

    inline bool IsBool(st::value_type T) noexcept { return T == st::value_type::boolean || T == st::value_type::trigger; }

    // A value in words: an enumeration by its name, a bool as true / false
    inline std::string ValueText(st::value_type T, const std::vector<std::string>& Names, float V, const std::string& Unit = {})
    {
        if (T == st::value_type::enumeration) { const int k = int(V); return k >= 0 && k < int(Names.size()) ? Names[k] : std::format("#{}", k); }
        if (IsBool(T)) return V != 0 ? "true" : "false";
        return Unit.empty() ? std::format("{:g}", V) : std::format("{:g} {}", V, Unit);
    }

    // A condition in words, as the cell shows it
    inline std::string CondText(const ld::condition& C, const ld::input& In)
    {
        const auto T = In.m_Type;
        if (C.m_Op == st::op::became_true)  return "became true";
        if (C.m_Op == st::op::became_false) return "became false";
        if (T == st::value_type::enumeration)
        {
            if (C.m_Op == st::op::eq) return "is " + ValueText(T, In.m_Names, C.m_A);
            if (C.m_Op == st::op::ne) return "not " + ValueText(T, In.m_Names, C.m_A);
            if (C.m_Op == st::op::in_set) { std::string R; for (int k = 0; k < 24; ++k) if ((std::uint32_t(C.m_A) >> k) & 1u) R += (R.empty() ? "" : ", ") + ValueText(T, In.m_Names, float(k)); return R.empty() ? "(none)" : R; }
        }
        if (IsBool(T) && C.m_Op == st::op::eq) return C.m_A != 0 ? "true" : "false";
        if (IsBool(T) && C.m_Op == st::op::ne) return C.m_A != 0 ? "false" : "true";
        constexpr const char* N[] = { "any", "==", "!=", ">", ">=", "<", "<=", "between" };
        if (C.m_Op == st::op::between) return std::format("{:g} .. {:g}", C.m_A, C.m_B);
        return std::format("{} {:g}", N[std::min(int(C.m_Op), 7)], C.m_A);
    }

    struct session;
    struct run_doc final : tl::document
    {
        session& m_S; explicit run_doc(session& S) : m_S(S) {}
        void          Rows(std::vector<tl::row_desc>& Out) override;
        void          PlaybackRange(tl::tick& A, tl::tick& B) override;
        std::string   SetPlaybackRange(tl::tick, tl::tick) override { return "the run's range is what was simulated"; }
        std::uint64_t Revision() override;
        std::string   Commit(const tl::plan&) override { return "the debug view is a record of the run: edit the states, then run again"; }
        void          Seek(tl::tick T) override;
    };
    // The Timeline tab: the selected state over its clip's source time (authoring). Rows: the clip, its events (the package's, read
    // here), each rhythm channel's touch-downs (generated), the exit (at its end: drag it), the Blend In and its per-source exceptions
    // (drag their ends). One gesture = one undoable edit.
    struct author_doc final : tl::document
    {
        session& m_S; explicit author_doc(session& S) : m_S(S) {}
        void          Rows(std::vector<tl::row_desc>& Out) override;
        void          PlaybackRange(tl::tick& A, tl::tick& B) override;
        std::string   SetPlaybackRange(tl::tick, tl::tick) override { return "the range is the clip's length"; }
        std::uint64_t Revision() override;
        std::string   Commit(const tl::plan& P) override { std::vector<tl::text_op> Ops; for (auto& E : P.m_Entries) Ops.push_back({ E.m_Kind == tl::item_kind::key ? 'k' : 's', E.m_Ref, E.m_New }); return Apply(P.m_Revision, Ops); }
        std::string   Apply(std::uint64_t Rev, std::span<const tl::text_op> Ops);
    };
    struct author_rows final : tl::row_type
    {
        session& m_S; explicit author_rows(session& S) : m_S(S) {}
        void Query(const tl::row_desc& R, const tl::query& Q, std::vector<tl::item>& Out) override;
    };
    enum : std::uint64_t { arow_clip = 1, arow_events = 2, arow_exit = 3, arow_blend = 4, arow_rhythm = 100, arow_from = 200 };

    struct run_rows final : tl::row_type
    {
        session& m_S; explicit run_rows(session& S) : m_S(S) {}
        void Query(const tl::row_desc& R, const tl::query& Q, std::vector<tl::item>& Out) override;
    };

    // The preview run, driven from the console (tests, the AI): queries, never undoable, never dirty the resource
    struct run_cmd : xundo::query_command_base
    {
        enum class kind { input, step, trace, restart, select, stop, rhythm, exit, timeline };
        session& m_S; kind m_Kind; const char* m_pHelp;
        xcmdline::parser::handle m_hA, m_hB, m_hC, m_hD;
        run_cmd(xundo::system& System, session& S, kind K, const char* pName, const char* pHelp) noexcept
            : query_command_base(System, pName, nullptr), m_S(S), m_Kind(K), m_pHelp(pHelp) { RegisterArguments(); }
        const char* getCommandHelp() const noexcept override { return m_pHelp; }
        void RegisterArguments() noexcept override
        {
            if (m_Kind == kind::input) { m_hA = m_Parser.addOption("Name", "The input's name", true, 1); m_hB = m_Parser.addOption("Value", "Its value (a bool: 0 / 1); 'off' ends the override", true, 1); }
            if (m_Kind == kind::exit) { m_hA = m_Parser.addOption("State", "The state's name", true, 1); m_hB = m_Parser.addOption("Rhythm", "A rhythm channel: the exit opens at its next touch-down", false, 1); m_hC = m_Parser.addOption("Event", "An event of the state's clip", false, 1); m_hD = m_Parser.addOption("End", "Seconds: the exit opens at its end", false, 1); }
            if (m_Kind == kind::timeline) m_hA = m_Parser.addOption("Plan", "An edit as a drag makes it: \"rev N; key row item tick; seg row item start end 0 0 0\" (6000 ticks per second); without it: the rows and their items", false, 1);
            if (m_Kind == kind::step)  m_hA = m_Parser.addOption("Ticks", "Simulation ticks to run (default 1)", false, 1);
            if (m_Kind == kind::select) { m_hA = m_Parser.addOption("State", "The state's name", false, 1); m_hB = m_Parser.addOption("Input", "Its condition on this input (or, without -State, the input itself)", false, 1); m_hC = m_Parser.addOption("Exit", "1: its exit cell", false, 1); }
        }
        std::string Query() noexcept override;
    };

    struct session : xeditor::descriptor_editor
    {
        enum class play { stopped, playing, paused };

        run_cmd m_CmdInput  { m_Undo, *this, run_cmd::kind::input,   "LocoInput",   "Overrides an input in Input Watch. Usage: LocoInput -Name \"Move Intent\" -Value 1 (-Value off: back to the script's value)" };
        run_cmd m_CmdStep   { m_Undo, *this, run_cmd::kind::step,    "LocoStep",    "Pauses the run (starting it if stopped) and steps it. Usage: LocoStep [-Ticks n]; returns the active state" };
        run_cmd m_CmdTrace  { m_Undo, *this, run_cmd::kind::trace,   "LocoTrace",   "The last tick's decision (JSON: every row's status, reason, exit, latch). Usage: LocoTrace" };
        run_cmd m_CmdSelect { m_Undo, *this, run_cmd::kind::select,  "LocoSelect",  "Selects a state, one of its condition cells or its exit cell, or an input. Usage: LocoSelect -State Stop [-Input Speed | -Exit 1] / LocoSelect -Input Speed" };
        run_cmd m_CmdRhythm { m_Undo, *this, run_cmd::kind::rhythm,  "LocoRhythm",  "The subject's rhythm channels baked over each state's clip: touch-down times (s) and the clip's length. Usage: LocoRhythm" };
        run_cmd m_CmdExit   { m_Undo, *this, run_cmd::kind::exit,    "LocoExit",    "Sets a state's exit (an undoable edit, the exit cell's picker). Usage: LocoExit -State Stop (-Rhythm \"Left foot\" | -Event Name | -End 1.2 | none: any time)" };
        run_cmd m_CmdTimeline{ m_Undo, *this, run_cmd::kind::timeline, "LocoTimeline", "The Timeline tab of the selected state: its rows and items (ticks, 6000 per second), or -Plan to edit them as a drag would (the exit's key, a blend's end)" };
        run_cmd m_CmdStop   { m_Undo, *this, run_cmd::kind::stop,    "LocoStop",    "Stops the run and turns every Input Watch override off. Usage: LocoStop" };
        run_cmd m_CmdRestart{ m_Undo, *this, run_cmd::kind::restart, "LocoRestart", "Restarts the run from the first state, paused. Usage: LocoRestart" };

        // the preview (the Skin editor's runtime, reused)
        xgeom_skin_editor::preview::runtime         m_Preview;
        xgeom_skin_editor::preview::render_settings m_Settings;
        xeditor::camera_toolbar                     m_CameraToolbar;
        xrsc::geom_skin                             m_GeomRef;
        xrsc::skeleton                              m_SkeletonRef;
        xrsc::anim_package                          m_PackageRef;
        std::uint64_t                               m_Loaded[3] = {};
        std::vector<xmath::fmat4>                   m_PoseWorlds;
        // the preview's blend: a state switch inertializes from the pose last shown (R238 step 1); run time in ticks drives it
        xanimation::inertializer                    m_Inert;
        xanimation::pose                            m_Shown[2], m_NewPose, m_NewPrev, m_NewPrev2;   // [0] the pose shown last, [1] the one before
        std::uint32_t                               m_ShownState = 0;
        std::uint64_t                               m_Ticks = 0, m_ShownTicks = 0;
        int                                         m_nShown = 0;
        double                                      m_ClipOffset = 0;
        bool                                        m_bBlendCut = false;    // the last switch interrupted a blend and cuts (When Interrupting: Cut)
        int                                         m_ShownClip = -1; float m_ShownTime = 0;   // the clip and time shown last (a crossfade keeps playing it)
        struct xfade { bool m_bActive = false, m_bFrozen = false; int m_Clip = -1; float m_From = 0, m_Elapsed = 0, m_Time = 0; xanimation::pose m_Frozen, m_Old; };
        xfade                                       m_XFade;                // the preview's crossfade (Blend How: Crossfade)
        bool                                        m_bInStep = false;  // the active state started in step with a rhythm channel   // the active state's clip time at its entry (start in step); clip time = time in state + this
        std::map<std::uint64_t, xanimation::rhythm::track> m_Tracks;     // (clip << 32 | bone name hash) -> the channel baked over the clip
        std::map<int, std::vector<std::vector<xmath::fvec3>>> m_Poses;   // clip -> each frame's grounded bone positions (pose match)
        float                                       m_MatchError = -1;  // the active state started pose matched: its error (m, RMS); -1: it did not
        std::function<void(xproperty::inspector&, const xproperty::type::object&, void*, std::string_view, const xproperty::any&, bool&)> m_OnDescCustom;
        std::string                                 m_PreviewNote;

        // the run (one evaluator: xanimation::state, the same the game runs)
        st::table                                   m_Table;
        st::runtime                                 m_RT;
        st::snapshot                                m_Snap;
        std::vector<st::decision_trace>             m_Trace;            // one per tick
        std::vector<st::snapshot>                   m_Snaps;            // the inputs each tick decided on (the cells' colours when inspecting)
        std::vector<std::string>                    m_Fired;            // per tick: the clip events that fired
        play                                        m_Play = play::stopped;
        float                                       m_Speed = 1.0f;
        double                                      m_Acc = 0;
        int                                         m_iInspect = -1;    // the tick inspected in Debug (-1: the latest)
        std::uint64_t                               m_TableRev = 1;

        // Input Watch: per input, overridden or the script's
        std::vector<char>                           m_Override;
        std::vector<float>                          m_OverrideValue;

        // the selection: always a state (the row); in it, a condition cell, the exit cell, or an input's header
        struct selection { int m_Row = 0; int m_Input = -1; bool m_bExit = false; bool m_bHeader = false; bool operator==(const selection&) const = default; };
        selection                                   m_Sel;
        selection                                   m_EditKey{ -1 };    // the cell the inline temporaries belong to
        float                                       m_EditA = 0, m_EditB = 0;
        xeditor::inspector_panel                    m_LocalInspector{ "Local Props" };
        selection                                   m_LocalBound{ -2 };
        std::string                                 m_LocalBefore;
        std::function<void(xproperty::inspector&, const xproperty::type::object&, void*, std::string_view, const xproperty::any&, bool&)> m_OnLocalCustom;

        // the Timeline tab (authoring the selected state over its clip)
        author_doc                                  m_ADoc{ *this };
        author_rows                                 m_ARows{ *this };
        tl::state                                   m_ATL;
        tl::transport                               m_ATr;              // its playhead: the stopped preview shows the selected state there
        tl::registry                                m_ATypes;
        int                                         m_ATLRow = -1;
        // the debug timeline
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
            m_Types[1] = &m_Rows; m_ATypes[1] = &m_ARows;
            m_OnLocalCustom = [this](xproperty::inspector&, const xproperty::type::object&, void*, std::string_view Path, const xproperty::any&, bool& bHandled)
            {
                if (Path.ends_with("InterruptedBy")) { bHandled = true; InterruptedByField(); }
                else if (Path.ends_with("StartInStep")) { bHandled = true; StartInStepField(); }
                else if (const auto k = Path.find("BlendFrom["); k != std::string_view::npos && Path.ends_with("/From")) { bHandled = true; BlendFromField(std::atoi(std::string(Path.substr(k + 10)).c_str())); }
                else if (Path.ends_with("/Clip") || Path == "Clip") { bHandled = true; ClipField(); }
            };
            m_LocalInspector.m_Inspector.m_OnCustomRenderReplaceValue.Register(m_OnLocalCustom);
            m_OnDescCustom = [this](xproperty::inspector& I, const xproperty::type::object& O, void* p, std::string_view Path, const xproperty::any& V, bool& bHandled)
            {
                if (Path.find("Rhythms[") == std::string_view::npos || !Path.ends_with("/Bone")) return;
                auto* pD = Desc(); if (!pD || pD->m_Skeleton.empty()) return;
                xeditor::bone_field::DrawFrom(xeditor::bone_field::Names(pD->m_Skeleton.m_Instance.m_Value), I, O, p, Path, V, bHandled);
            };
            m_DescriptorInspector.m_Inspector.m_OnCustomRenderReplaceValue.Register(m_OnDescCustom);
            if (pDevice) (void)m_Preview.Init(*pDevice);
            AddPanel("Conditions",  dock::left,        [this] { RenderConditions(); });
            AddPanel("Input Watch", dock::left_bottom, [this] { RenderInputWatch(); });
            AddPanel("Preview",     dock::center,      [this] { RenderPreview(); }, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            AddPanel("Descriptor",  dock::right,       [this] { m_DescriptorInspector.Show(); });
            AddPanel("Local Props", dock::right_bottom,      [this] { RenderLocalProps(); });
            AddPanel("Timeline",    dock::bottom_wide, [this] { RenderTimeline(); });
            AddPanel("Debug",       dock::bottom_wide, [this] { RenderDebug(); });
            m_ShowPanel = "Timeline";      // the bottom strip opens on the selected state's Timeline (Debug is the run's record)
            Stop();
        }
        ~session() override { m_Preview.Release(); }
        int LayoutVersion() const noexcept override { return 4; }     // layout v2 (R231) + the Timeline tab
        float LeftDockRatio() const noexcept override { return 0.42f; } // the Conditions table is the editor's centre

        ld::descriptor* Desc() noexcept { return m_Document.isLoaded() ? static_cast<ld::descriptor*>(m_Document.m_pDescriptor.get()) : nullptr; }

        //------------------------------------------------------------------------------------
        // Edits: one undoable snapshot edit each (the same command an inspector edit makes)
        //------------------------------------------------------------------------------------
        std::string Snapshot() noexcept { auto* pD = Desc(); xproperty::settings::context C; return pD ? xproperty::ui::undo::SnapshotToString(*pD->getProperties(), pD, C) : std::string{}; }
        template<typename T_FN> void Edit(const char* pLabel, T_FN&& Fn) noexcept
        {
            auto* pD = Desc(); if (!pD) return;
            const auto Before = Snapshot();
            Fn(*pD);
            const auto After = Snapshot();
            if (Before != After) (void)m_Undo.Execute(std::format("SnapshotEdit -Label {} -Before {} -After {}", xeditor::Quote(pLabel), xeditor::Quote(Before), xeditor::Quote(After)));
            BindDescriptorInspector(); m_LocalBound = { -2 };
        }
        void OnDescriptorReplaced() noexcept override { m_LocalBound = { -2 }; ApplyEdits(); }

        //------------------------------------------------------------------------------------
        // Inputs: the script's value (in the preview: the Default - the script runs in the game) or the user's override
        //------------------------------------------------------------------------------------
        void SyncInputs() noexcept
        {
            auto* pD = Desc(); const std::size_t n = pD ? pD->m_Inputs.size() : 0;
            if (m_Override.size() != n) { m_Override.resize(n, 0); m_OverrideValue.resize(n, 0); }
        }
        float InputValue(int i) noexcept { auto* pD = Desc(); return m_Override[i] ? m_OverrideValue[i] : pD->m_Inputs[i].m_Default; }

        //------------------------------------------------------------------------------------
        // The run
        //------------------------------------------------------------------------------------
        void Stop() noexcept
        {
            auto* pD = Desc();
            m_Table = pD ? pD->ToTable() : st::table{};
            m_RT.Begin(m_Table); m_Snap.Init(m_Table); SyncInputs();
            m_Trace.clear(); m_Snaps.clear(); m_Fired.clear(); m_iInspect = -1; m_Acc = 0; ++m_TableRev; m_Play = play::stopped; m_ClipOffset = 0; m_bInStep = false; m_MatchError = -1; m_bBlendCut = false; m_RT.m_BlendLeft = 0; m_XFade.m_bActive = false;
        }
        void Start(play P) noexcept { Stop(); m_Play = P; }

        // The table changed (an edit): the run keeps its state and time; the new table applies from the next decision (a revision boundary)
        void ApplyEdits() noexcept
        {
            auto* pD = Desc(); if (!pD) return;
            m_Table = pD->ToTable(); SyncInputs();
            if (m_Snap.m_Values.size() != m_Table.m_Inputs.size()) m_Snap.Init(m_Table);
            if (m_Table.Find(m_RT.m_Active) < 0) m_RT.Begin(m_Table);
            ++m_TableRev;
            if (m_Sel.m_Row >= int(pD->m_States.size())) m_Sel = { std::max(0, int(pD->m_States.size()) - 1) };
            if (m_Sel.m_Input >= int(pD->m_Inputs.size())) m_Sel.m_Input = -1, m_Sel.m_bHeader = false;
        }

        xanim_package::anim_package* Package() noexcept { return m_PackageRef.empty() ? nullptr : xresource::g_Mgr.getResource(m_PackageRef); }

        // The package's clips (stable id, name), read from its descriptor: what the clip picker lists, how an id becomes a clip
        struct clip_event { std::string m_Name; std::int64_t m_Tick = 0, m_End = -1; std::string m_Kind, m_Bone; };
        struct clip_entry { std::uint64_t m_Id; std::string m_Name; std::vector<std::string> m_Events; std::vector<clip_event> m_Ev; };
        std::vector<clip_entry>                     m_ClipList;
        std::uint64_t                               m_ClipListOf = ~0ull;
        const std::vector<clip_entry>& Clips() noexcept
        {
            auto* pD = Desc(); const std::uint64_t Pkg = pD ? pD->m_Package.m_Instance.m_Value : 0;
            if (Pkg == m_ClipListOf) return m_ClipList;
            m_ClipListOf = Pkg; m_ClipList.clear();
            if (!Pkg) return m_ClipList;
            std::wstring Info;
            xresource::full_guid G; G.m_Instance = pD->m_Package.m_Instance; G.m_Type = pD->m_Package.m_Type;
            xresource_editor::g_LibMgr.getNodeInfo(m_Document.m_LibraryGuid, G, [&](xresource_editor::library_db::info_node& N) { Info = N.m_Path; });
            if (Info.empty()) return m_ClipList;
            xanim_package_desc::descriptor PD; xproperty::settings::context C;
            if (PD.Serialize(true, (std::filesystem::path(Info).parent_path() / L"Descriptor.txt").wstring(), C)) return m_ClipList;
            for (auto& S : PD.m_ImportSources) for (auto& Clip : S.m_Clips) if (!Clip.m_bDelete)
            {
                clip_entry E{ xanim_package_desc::ClipId(S, Clip), Clip.m_Name };
                for (auto& Ev : Clip.m_Events) if (!Ev.m_Name.empty() && std::find(E.m_Events.begin(), E.m_Events.end(), Ev.m_Name) == E.m_Events.end()) E.m_Events.push_back(Ev.m_Name);
                for (auto& Ev : Clip.m_Events)
                {
                    const char* pKind = "Marker"; for (const auto& K : xanim_package_desc::event_kind_v) if (K.m_Value == static_cast<std::uint32_t>(Ev.m_Kind)) pKind = K.m_pName;
                    E.m_Ev.push_back({ Ev.m_Name, Ev.m_Tick, Ev.m_EndTick, pKind, Ev.m_Bone });
                }
                m_ClipList.push_back(std::move(E));
            }
            return m_ClipList;
        }
        const clip_entry* ClipEntry(std::uint64_t Id) noexcept { if (Id) for (auto& E : Clips()) if (E.m_Id == Id) return &E; return nullptr; }
        // A state's clip length in seconds (the compiled clip); 0: none
        double ClipLength(std::uint32_t StateId) noexcept { auto* pP = Package(); const int c = ClipOf(StateId); if (!pP || c < 0) return 0; auto& C = pP->getClips()[c]; return C.m_FPS > 0 ? double(C.m_nFrames) / C.m_FPS : 0; }
        std::string ClipName(std::uint64_t Id) noexcept { if (!Id) return {}; for (auto& E : Clips()) if (E.m_Id == Id) return E.m_Name; return {}; }
        int ClipOf(std::uint32_t StateId) noexcept
        {
            auto* pD = Desc(); auto* pP = Package(); if (!pD || !pP) return -1;
            const int i = pD->FindState(StateId); if (i < 0) return -1;
            const auto Name = ClipName(pD->m_States[i].m_Clip);
            return Name.empty() ? -1 : pP->findClipIndex(xstrtool::CRC32(Name));
        }

        // The Clip property's value: a drop-down of the package's clips with a search box at its top
        void ClipField() noexcept
        {
            auto* pD = Desc(); if (!pD || m_Sel.m_Row < 0 || m_Sel.m_Row >= int(pD->m_States.size())) return;
            const auto Cur = pD->m_States[m_Sel.m_Row].m_Clip;
            const auto Name = ClipName(Cur);
            const bool bBroken = Cur && Name.empty();
            if (bBroken) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.45f, 0.42f, 1.0f));
            ImGui::SetNextItemWidth(-1);
            const bool bOpen = ImGui::BeginCombo("##clip", !Cur ? "(none)" : bBroken ? "(a clip the package no longer has)" : Name.c_str(), ImGuiComboFlags_HeightLarge);
            if (bBroken) ImGui::PopStyleColor();
            if (!bOpen) return;
            static char Filter[64] = {};
            if (ImGui::IsWindowAppearing()) { Filter[0] = 0; ImGui::SetKeyboardFocusHere(); }
            ImGui::SetNextItemWidth(-1);
            ImGui::InputTextWithHint("##filter", "type to filter the clips", Filter, sizeof(Filter));
            const auto Lower = [](std::string S) { for (auto& c : S) c = char(std::tolower(static_cast<unsigned char>(c))); return S; };
            const std::string F = Lower(Filter);
            const int Row = m_Sel.m_Row;
            if (ImGui::Selectable("(none)", !Cur)) Edit("Pick clip", [&](ld::descriptor& D) { D.m_States[Row].m_Clip = 0; });
            if (Clips().empty()) ImGui::TextDisabled(pD->m_Package.empty() ? "No package: set it in the Descriptor panel" : "The package has no clips");
            for (auto& E : Clips())
                if (F.empty() || Lower(E.m_Name).find(F) != std::string::npos)
                    if (ImGui::Selectable(E.m_Name.c_str(), E.m_Id == Cur)) { const auto Id = E.m_Id; Edit("Pick clip", [&](ld::descriptor& D) { D.m_States[Row].m_Clip = Id; }); break; }
            ImGui::EndCombo();
        }

        // A clip's local pose at a time (the same frame / blend arithmetic as the package editor's ComputeAnimatedBoneWorlds)
        static void SampleLocal(const xanim_package::anim_package& P, int c, float TimeSeconds, xanimation::pose& Out) noexcept
        {
            const auto& Clip = P.getClips()[c]; const int n = Clip.m_nFrames; Out.resize(int(P.m_nBones));
            if (n <= 0) return;
            const float F = TimeSeconds * Clip.m_FPS; int f0 = int(F), f1 = f0 + 1;
            if (Clip.m_bLoop) { f0 = ((f0 % n) + n) % n; f1 = ((f1 % n) + n) % n; } else { f0 = std::clamp(f0, 0, n - 1); f1 = std::clamp(f1, 0, n - 1); }
            const auto A = P.getClipFrame(c, f0), B = P.getClipFrame(c, f1); const float t = F - std::floor(F);
            for (int i = 0; i < int(P.m_nBones); ++i) Out.set(i, xmath::transform3::fromBlend(A[i], B[i], t));
        }

        // A rhythm channel baked over a clip: the effector's positions (forward kinematics per frame) -> its contacts -> phase and touch-downs
        const xanimation::rhythm::track* Track(int c, const ld::rhythm_channel& R) noexcept
        {
            auto* pP = Package(); auto* pSk = m_SkeletonRef.empty() ? nullptr : xresource::g_Mgr.getResource(m_SkeletonRef);
            if (!pP || !pSk || c < 0 || R.m_Bone.empty() || pP->m_nBones != pSk->getBones().size()) return nullptr;
            const std::uint32_t H = xstrtool::CRC32(R.m_Bone); const std::uint64_t Key = (std::uint64_t(c) << 32) | H;
            if (auto it = m_Tracks.find(Key); it != m_Tracks.end()) return &it->second;
            const int b = pSk->findBoneIndex(H); if (b < 0) return nullptr;
            const auto& Clip = pP->getClips()[c]; auto Bones = pSk->getBones(); const auto RM = pP->getClipRootMotion(c);
            std::vector<xmath::fvec3> P(std::max(0, int(Clip.m_nFrames))); std::vector<xmath::fmat4> Wd(Bones.size());
            for (int f = 0; f < int(Clip.m_nFrames); ++f)
            {
                const auto F = pP->getClipFrame(c, f);
                for (int i = 0; i <= b; ++i) { const auto L = F[i].toMatrix(); Wd[i] = Bones[i].m_iParent < 0 ? L : Wd[Bones[i].m_iParent] * L; }   // (parents come first)
                P[f] = Wd[b].TransformPosition(xmath::fvec3(0, 0, 0));
                if (f < int(RM.size())) P[f] = P[f] + RM[f];      // an in-place clip's planted foot slides back at the walk's speed: put the travel back (ponytail: the root's turn is not, curved clips detect less)
            }
            return &(m_Tracks[Key] = xanimation::rhythm::track::FromContacts(xanimation::FindContacts(P, Clip.m_FPS), Clip.m_FPS, int(Clip.m_nFrames), Clip.m_bLoop));
        }
        // A clip's frames as grounded bone positions (forward kinematics, the root's ground point removed): what pose match compares
        const std::vector<std::vector<xmath::fvec3>>* ClipPoses(int c) noexcept
        {
            auto* pP = Package(); auto* pSk = m_SkeletonRef.empty() ? nullptr : xresource::g_Mgr.getResource(m_SkeletonRef);
            if (!pP || !pSk || c < 0 || pP->m_nBones != pSk->getBones().size()) return nullptr;
            if (auto it = m_Poses.find(c); it != m_Poses.end()) return &it->second;
            const auto& Clip = pP->getClips()[c]; auto Bones = pSk->getBones();
            auto& Out = m_Poses[c]; Out.resize(std::size_t(std::max(0, int(Clip.m_nFrames)))); std::vector<xmath::fmat4> Wd(Bones.size());
            for (int f = 0; f < int(Clip.m_nFrames); ++f)
            {
                const auto F = pP->getClipFrame(c, f); auto& P = Out[std::size_t(f)]; P.resize(Bones.size());
                for (std::size_t i = 0; i < Bones.size(); ++i) { const auto L = F[i].toMatrix(); Wd[i] = Bones[i].m_iParent < 0 ? L : Wd[Bones[i].m_iParent] * L; P[i] = Wd[i].TransformPosition(xmath::fvec3(0, 0, 0)); }
                xanimation::pose_match::Grounded(P);
            }
            return &Out;
        }
        const ld::rhythm_channel* Rhythm(std::uint32_t Id) noexcept { auto* pD = Desc(); if (pD && Id) for (auto& R : pD->m_Rhythms) if (R.m_Id == Id) return &R; return nullptr; }

        // A Blend In exception's From: one of the other states
        void BlendFromField(int k) noexcept
        {
            auto* pD = Desc(); if (!pD || m_Sel.m_Row < 0 || m_Sel.m_Row >= int(pD->m_States.size())) return;
            const int Row = m_Sel.m_Row; auto& S = pD->m_States[Row]; if (k < 0 || k >= int(S.m_BlendFrom.size())) return;
            const auto Cur = S.m_BlendFrom[k].m_From;
            ImGui::SetNextItemWidth(-1);
            if (!ImGui::BeginCombo(std::format("##from{}", k).c_str(), Cur ? StateName(Cur).c_str() : "(pick a state)")) return;
            for (auto& O : pD->m_States)
                if (O.m_Id != S.m_Id && ImGui::Selectable(O.m_Name.c_str(), O.m_Id == Cur)) { const auto Id = O.m_Id; Edit("Blend from", [&](ld::descriptor& D) { D.m_States[Row].m_BlendFrom[k].m_From = Id; }); break; }
            ImGui::EndCombo();
        }

        // StartInStep: "(clip start)" or one of the subject's rhythm channels
        void StartInStepField() noexcept
        {
            auto* pD = Desc(); if (!pD || m_Sel.m_Row < 0 || m_Sel.m_Row >= int(pD->m_States.size())) return;
            const int Row = m_Sel.m_Row; const auto Cur = pD->m_States[Row].m_StartInStep; const auto* pR = Rhythm(Cur);
            ImGui::SetNextItemWidth(-1);
            if (!ImGui::BeginCombo("##instep", !Cur ? "at the clip's start" : Cur == ld::start_pose_match_v ? "pose matched" : pR ? ("in step with " + pR->m_Name).c_str() : "(a channel the subject no longer has)")) return;
            const auto Set = [&](std::uint32_t Id) { Edit("Start in step", [&](ld::descriptor& D) { D.m_States[Row].m_StartInStep = Id; }); };
            if (ImGui::Selectable("at the clip's start", !Cur)) Set(0);
            for (auto& R : pD->m_Rhythms) if (ImGui::Selectable(("in step with " + R.m_Name).c_str(), R.m_Id == Cur)) { Set(R.m_Id); break; }
            if (ImGui::Selectable("pose matched", Cur == ld::start_pose_match_v)) Set(ld::start_pose_match_v);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("The clip starts at its frame whose pose - and where it is heading - is nearest the character's at the switch");
            if (pD->m_Rhythms.empty()) ImGui::TextDisabled("No rhythm channels: add them in the Descriptor panel (Rhythms)");
            ImGui::EndCombo();
        }

        void Step() noexcept
        {
            auto* pD = Desc(); if (!pD) return;
            SyncInputs();
            m_Snap.m_Values.resize(m_Table.m_Inputs.size()); m_Snap.m_Prev.resize(m_Table.m_Inputs.size());
            for (int i = 0; i < int(m_Snap.m_Values.size()); ++i) m_Snap.m_Values[i] = InputValue(i);
            const std::uint32_t Before = m_RT.m_Active; const double T0 = m_RT.m_TimeInState + m_ClipOffset; const bool bWasBlending = m_RT.m_BlendLeft > 0;
            m_Snaps.push_back(m_Snap);
            m_Trace.push_back(m_RT.Decide(m_Table, m_Snap, m_Trace.size() + 1));
            m_RT.Advance(m_Table, tick_dt_v); ++m_Ticks;
            // entered a state: its clip starts at its start, or in step with a rhythm channel (the phase the previous clip had on it)
            if (m_RT.m_Active != Before)
            {
                m_ClipOffset = 0; m_bInStep = false; m_MatchError = -1;
                const int si = pD->FindState(m_RT.m_Active);
                m_bBlendCut = si >= 0 && bWasBlending && pD->m_States[si].m_WhenInterrupting == ld::on_interrupt::cut;
                m_RT.m_BlendLeft = si < 0 || m_bBlendCut ? 0 : pD->m_States[si].BlendTime(Before);     // the table's "wait" reads it
                if (const auto* pR = si >= 0 ? Rhythm(pD->m_States[si].m_StartInStep) : nullptr)
                    if (const auto *pOld = Track(ClipOf(Before), *pR), *pNew = Track(ClipOf(m_RT.m_Active), *pR); pOld && pNew)
                        if (const float Ph = pOld->Phase(float(T0 + tick_dt_v)); Ph >= 0)
                            if (const float t = pNew->TimeInStep(Ph, pOld->Period(float(T0 + tick_dt_v))); t >= 0) { m_ClipOffset = t; m_bInStep = true; }
                // pose matched: the previous clip's pose at the switch (and its next frame: where it is heading) searched in the new clip
                if (si >= 0 && pD->m_States[si].m_StartInStep == ld::start_pose_match_v)
                    if (const auto *pOld = ClipPoses(ClipOf(Before)), *pNew = ClipPoses(ClipOf(m_RT.m_Active)); pOld && pNew && !pOld->empty())
                    {
                        const auto& OC = Package()->getClips()[ClipOf(Before)]; const int n = int(pOld->size()); const int bi = pD->FindState(Before);
                        const bool bLoop = bi >= 0 && pD->m_States[bi].m_bLoop; int f = int(std::lround((T0 + tick_dt_v) * OC.m_FPS));
                        f = bLoop ? ((f % n) + n) % n : std::clamp(f, 0, n - 1); const int f1 = bLoop ? (f + 1) % n : std::min(f + 1, n - 1);
                        const auto& NC = Package()->getClips()[ClipOf(m_RT.m_Active)];
                        if (const auto M = xanimation::pose_match::Best(*pNew, NC.m_FPS, pD->m_States[si].m_bLoop, (*pOld)[std::size_t(f)], (*pOld)[std::size_t(f1)]); M.m_Frame >= 0) { m_ClipOffset = M.m_Time; m_MatchError = M.m_Error; }
                    }
            }
            // the clip's events crossed this tick (state instance time on the clip's own clock); a named exit opens on its marker
            std::string Fired;
            if (m_RT.m_Active == Before)
                if (auto* pP = Package(); pP) if (const int c = ClipOf(m_RT.m_Active); c >= 0)
                {
                    auto& Clip = pP->getClips()[c]; const double L = Clip.m_FPS > 0 ? double(Clip.m_nFrames) / Clip.m_FPS : 0;
                    const auto* pS = &pD->m_States[pD->FindState(m_RT.m_Active)];
                    const double a = L > 0 && pS->m_bLoop ? std::fmod(T0, L) : T0, b = a + tick_dt_v;
                    const auto Crossed = [&](double t) { return (t > a && t <= b) || (L > 0 && b > L && t > a - L && t <= b - L); };
                    if (pS->m_Exit == st::exit_kind::named && pS->m_ExitRhythm)
                        if (const auto* pR = Rhythm(pS->m_ExitRhythm)) if (const auto* pT = Track(c, *pR))
                            for (float d : pT->m_Down) if (Crossed(d)) { m_RT.Signal(m_Table, ld::ExitMarkerId(*pS)); Fired += pR->m_Name + " touch-down "; break; }
                    for (auto& E : pP->getClipEvents(c))
                    {
                        if (Crossed(E.m_Time))
                        {
                            if (pS->m_Exit == st::exit_kind::named && !pS->m_ExitRhythm && E.m_NameHash == xstrtool::CRC32(pS->m_ExitMarker)) { m_RT.Signal(m_Table, ld::MarkerId(pS->m_ExitMarker)); Fired += pS->m_ExitMarker + " "; }
                            else Fired += std::format("#{:08X} ", E.m_NameHash);
                        }
                    }
                }
            m_Fired.push_back(Fired);
            m_Snap.Next();
            if (m_Trace.size() > 30 * 60) { m_Trace.erase(m_Trace.begin()); m_Snaps.erase(m_Snaps.begin()); m_Fired.erase(m_Fired.begin()); if (m_iInspect > 0) --m_iInspect; }     // (one minute kept)
        }

        void Render() noexcept override
        {
            if (m_Document.isLoaded() && m_Document.m_bDirty) ApplyEdits();
            if (auto* p = Desc()) for (auto& R : p->m_Rhythms) if (!R.m_Id) { R.m_Id = p->m_NextId++; m_Document.m_bDirty = true; }   // a channel added in the panel gets its id
            const float Dt = std::min(ImGui::GetIO().DeltaTime, 0.1f) * m_Speed;
            if (m_Play == play::playing && m_iInspect < 0)
            {
                m_Acc += Dt;
                for (int n = 0; m_Acc >= tick_dt_v && n < 8; ++n) { m_Acc -= tick_dt_v; Step(); }
            }
            descriptor_editor::Render();
        }

        const st::decision_trace* Shown() const noexcept
        {
            if (m_Trace.empty()) return nullptr;
            return &m_Trace[m_iInspect < 0 ? m_Trace.size() - 1 : std::min<std::size_t>(m_iInspect, m_Trace.size() - 1)];
        }
        std::string StateName(std::uint32_t Id) noexcept { if (auto* pD = Desc()) if (const int i = pD->FindState(Id); i >= 0) return pD->m_States[i].m_Name; return "-"; }

        //------------------------------------------------------------------------------------
        // Conditions: the table
        //------------------------------------------------------------------------------------
        // The values the cells are coloured by: the inspected / last tick's while running, the current inputs when stopped
        st::snapshot ShownSnapshot() noexcept
        {
            if (m_Play != play::stopped && !m_Snaps.empty()) return m_Snaps[m_iInspect < 0 ? m_Snaps.size() - 1 : std::min<std::size_t>(m_iInspect, m_Snaps.size() - 1)];
            st::snapshot S; SyncInputs(); for (int i = 0; i < int(m_Override.size()); ++i) S.m_Values.push_back(InputValue(i)); S.m_Prev = S.m_Values; return S;
        }

        // A cell's area: hover = faded blue border, selected = blue outline; returns true when clicked
        static bool CellArea(const char* pId, bool bSelected, ImVec2& Min, ImVec2& Max) noexcept
        {
            Min = ImGui::GetCursorScreenPos(); const ImVec2 Size(ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight());
            Max = ImVec2(Min.x + Size.x, Min.y + Size.y);
            bool bClicked = false;
            if (!bSelected)
            {
                bClicked = ImGui::InvisibleButton(pId, Size);
                if (ImGui::IsItemHovered()) ImGui::GetWindowDrawList()->AddRect(Min, Max, blue_faded_v, 2.0f, ImDrawFlags_None, 2.0f);
            }
            else ImGui::GetWindowDrawList()->AddRect(Min, Max, blue_v, 2.0f, ImDrawFlags_None, 2.0f);
            return bClicked;
        }
        static void CellText(ImVec2 Min, const std::string& T, ImU32 Col = IM_COL32(230, 230, 230, 255)) noexcept
        {
            ImGui::GetWindowDrawList()->AddText(ImVec2(Min.x + 4, Min.y + ImGui::GetStyle().FramePadding.y), Col, T.c_str());
        }
        void SelectCell(const selection& S) noexcept { m_Sel = S; }

        int FindCond(const ld::state& S, std::uint32_t InputId) const noexcept { for (int k = 0; k < int(S.m_Conditions.size()); ++k) if (S.m_Conditions[k].m_Input == InputId) return k; return -1; }

        void SetCondition(int Row, std::uint32_t InputId, std::optional<ld::condition> C) noexcept
        {
            Edit(C ? "Edit condition" : "Remove condition", [&](ld::descriptor& D)
            {
                auto& V = D.m_States[Row].m_Conditions;
                const int k = FindCond(D.m_States[Row], InputId);
                if (!C) { if (k >= 0) V.erase(V.begin() + k); return; }
                C->m_Input = InputId;
                if (k >= 0) V[k] = *C; else V.push_back(*C);
            });
        }

        void ConditionEditor(int Row, int iIn) noexcept
        {
            auto* pD = Desc(); auto& In = pD->m_Inputs[iIn]; auto& S = pD->m_States[Row];
            const int k = FindCond(S, In.m_Id);
            ld::condition C = k >= 0 ? S.m_Conditions[k] : ld::condition{ In.m_Id, st::op::any, 0, 0 };
            if (!(m_EditKey == m_Sel)) { m_EditKey = m_Sel; m_EditA = C.m_A; m_EditB = C.m_B; }
            const float W = ImGui::GetContentRegionAvail().x;
            if (In.m_Type == st::value_type::enumeration)
            {
                int Cur = k < 0 ? 0 : C.m_Op == st::op::eq ? 1 : C.m_Op == st::op::ne ? 2 : C.m_Op == st::op::in_set ? 3 : 0;
                ImGui::SetNextItemWidth(58);
                if (ImGui::Combo("##op", &Cur, "-\0is\0is not\0any of\0"))
                {
                    if (Cur == 0) SetCondition(Row, In.m_Id, std::nullopt);
                    else { C.m_Op = Cur == 1 ? st::op::eq : Cur == 2 ? st::op::ne : st::op::in_set; if (Cur == 3) C.m_A = float(1u << std::clamp(int(C.m_A), 0, 23)); else if (C.m_Op != st::op::in_set && C.m_A >= In.m_Names.size()) C.m_A = 0; SetCondition(Row, In.m_Id, C); }
                    return;
                }
                if (k < 0) return;
                ImGui::SameLine(0, 2); ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
                if (!ImGui::BeginCombo("##val", CondText(C, In).c_str())) return;
                for (int v = 0; v < int(In.m_Names.size()) && v < 24; ++v)
                {
                    if (C.m_Op == st::op::in_set)
                    {
                        bool b = (std::uint32_t(C.m_A) >> v) & 1u;
                        if (ImGui::Checkbox(In.m_Names[v].c_str(), &b)) { C.m_A = float(b ? (std::uint32_t(C.m_A) | (1u << v)) : (std::uint32_t(C.m_A) & ~(1u << v))); SetCondition(Row, In.m_Id, C); break; }
                    }
                    else if (ImGui::Selectable(In.m_Names[v].c_str(), int(C.m_A) == v)) { C.m_A = float(v); SetCondition(Row, In.m_Id, C); break; }
                }
                if (In.m_Names.empty()) ImGui::TextDisabled("No names yet: select the input's header and add its Names");
                ImGui::EndCombo();
                return;
            }
            if (IsBool(In.m_Type))
            {
                constexpr const char* Items[] = { "-", "true", "false", "became true", "became false" };
                int Cur = k < 0 ? 0 : C.m_Op == st::op::became_true ? 3 : C.m_Op == st::op::became_false ? 4 : ((C.m_Op == st::op::eq) == (C.m_A != 0)) ? 1 : 2;
                ImGui::SetNextItemWidth(W);
                if (ImGui::Combo("##op", &Cur, Items, 5))
                {
                    if (Cur == 0) SetCondition(Row, In.m_Id, std::nullopt);
                    else SetCondition(Row, In.m_Id, ld::condition{ In.m_Id, Cur == 3 ? st::op::became_true : Cur == 4 ? st::op::became_false : st::op::eq, Cur == 1 ? 1.0f : 0.0f, 0 });
                }
                return;
            }
            constexpr const char* Items[] = { "-", "==", "!=", ">", ">=", "<", "<=", "between" };
            int Cur = k < 0 ? 0 : std::min(int(C.m_Op), 7);
            ImGui::SetNextItemWidth(58);
            if (ImGui::Combo("##op", &Cur, Items, 8))
            {
                if (Cur == 0) SetCondition(Row, In.m_Id, std::nullopt);
                else { C.m_Op = st::op(Cur); SetCondition(Row, In.m_Id, C); }
                return;
            }
            if (k < 0) return;
            const bool bInt = In.m_Type == st::value_type::integer;
            const auto Value = [&](const char* pId, float& V, float Width) -> bool
            {
                ImGui::SameLine(0, 2); ImGui::SetNextItemWidth(Width);
                if (bInt) { int I = int(V); if (ImGui::DragInt(pId, &I, 0.1f)) V = float(I); }
                else ImGui::DragFloat(pId, &V, 0.01f, 0, 0, "%g");
                return ImGui::IsItemDeactivatedAfterEdit();
            };
            const float Rest = std::max(30.0f, ImGui::GetContentRegionAvail().x - 60 - 2);
            bool bCommit = false;
            if (C.m_Op == st::op::between) { bCommit |= Value("##a", m_EditA, Rest * 0.5f - 1); bCommit |= Value("##b", m_EditB, Rest * 0.5f - 1); }
            else bCommit |= Value("##a", m_EditA, Rest);
            if (bCommit) { C.m_A = m_EditA; C.m_B = m_EditB; SetCondition(Row, In.m_Id, C); }
        }

        void ExitEditor(int Row) noexcept
        {
            auto* pD = Desc(); auto& S = pD->m_States[Row];
            if (!(m_EditKey == m_Sel)) { m_EditKey = m_Sel; m_EditA = S.m_Length; }
            int Cur = int(S.m_Exit);
            ImGui::SetNextItemWidth(S.m_Exit == st::exit_kind::immediate ? ImGui::GetContentRegionAvail().x : 84);
            if (ImGui::Combo("##exit", &Cur, "any time\0at its end\0on a marker\0"))
                Edit("Edit exit", [&](ld::descriptor& D) { auto& X = D.m_States[Row]; X.m_Exit = st::exit_kind(Cur); if (X.m_Exit == st::exit_kind::at_end && X.m_Length <= 0) X.m_Length = 1; });
            if (S.m_Exit == st::exit_kind::at_end)
            {
                ImGui::SameLine(0, 2); ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
                ImGui::DragFloat("##len", &m_EditA, 0.01f, 0, 60, "%.2f s");
                if (ImGui::IsItemDeactivatedAfterEdit()) Edit("Edit exit", [&](ld::descriptor& D) { D.m_States[Row].m_Length = m_EditA; });
            }
            else if (S.m_Exit == st::exit_kind::named)
            {
                ImGui::SameLine(0, 2); ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
                if (!ImGui::BeginCombo("##marker", ExitMarkerText(S).c_str(), ImGuiComboFlags_HeightLarge)) return;
                const auto Set = [&](std::string Event, std::uint32_t Rhythm) { Edit("Edit exit", [&](ld::descriptor& D) { D.m_States[Row].m_ExitMarker = Event; D.m_States[Row].m_ExitRhythm = Rhythm; }); };
                ImGui::SeparatorText("A touch-down of");    // generated from the subject's motion (R237): the switch waits for a planted foot
                for (auto& R : pD->m_Rhythms) if (ImGui::Selectable((R.m_Name + "##r").c_str(), S.m_ExitRhythm == R.m_Id)) { Set({}, R.m_Id); break; }
                if (pD->m_Rhythms.empty()) ImGui::TextDisabled("No rhythm channels: add them in the Descriptor panel (Rhythms)");
                ImGui::SeparatorText("An event of its clip");
                const auto Clip = ClipName(S.m_Clip); const clip_entry* pC = nullptr; for (auto& E : Clips()) if (E.m_Id == S.m_Clip) pC = &E;
                if (pC) for (auto& Ev : pC->m_Events) if (ImGui::Selectable((Ev + "##e").c_str(), !S.m_ExitRhythm && S.m_ExitMarker == Ev)) { Set(Ev, 0); break; }
                if (!pC || pC->m_Events.empty()) ImGui::TextDisabled(Clip.empty() ? "No clip: pick one in Local Props" : "Its clip has no events (add them in the package editor)");
                ImGui::EndCombo();
            }
        }

        // What a named exit waits for, in words
        std::string ExitMarkerText(const ld::state& S) noexcept
        {
            if (S.m_ExitRhythm) { const auto* pR = Rhythm(S.m_ExitRhythm); return pR ? pR->m_Name + " touch-down" : "(a channel the subject no longer has)"; }
            return S.m_ExitMarker.empty() ? "(pick a marker)" : S.m_ExitMarker;
        }

        std::string ExitText(const ld::state& S) { return S.m_Exit == st::exit_kind::immediate ? "any time" : S.m_Exit == st::exit_kind::at_end ? std::format("at its end, {:g} s", S.m_Length) : "on " + ExitMarkerText(S); }

        void AddState(int At, const ld::state* pCopy) noexcept
        {
            Edit(pCopy ? "Duplicate state" : "Add state", [&](ld::descriptor& D)
            {
                ld::state S = pCopy ? *pCopy : ld::state{}; S.m_Id = D.m_NextId++; S.m_Name = pCopy ? S.m_Name + " copy" : std::format("State {}", S.m_Id);
                D.m_States.insert(D.m_States.begin() + std::clamp(At, 0, int(D.m_States.size())), S);
            });
            m_Sel = { std::clamp(At, 0, int(Desc()->m_States.size()) - 1) };
        }
        void DeleteState(int Row) noexcept
        {
            Edit("Delete state", [&](ld::descriptor& D)
            {
                const std::uint32_t Id = D.m_States[Row].m_Id; D.m_States.erase(D.m_States.begin() + Row);
                for (auto& S : D.m_States) std::erase(S.m_BreakLock, Id);
                if (D.m_Initial == Id) D.m_Initial = 0; if (D.m_Fallback == Id) D.m_Fallback = 0;
            });
            m_Sel = { std::max(0, Row - 1) };
        }
        void MoveState(int From, int To) noexcept
        {
            if (From == To) return;
            Edit("Move state", [&](ld::descriptor& D) { auto S = D.m_States[From]; D.m_States.erase(D.m_States.begin() + From); D.m_States.insert(D.m_States.begin() + To, S); });
            m_Sel = { To };
        }
        // A new input: it goes to the Input Watch; the user then adds it to the table (R235)
        void AddInput() noexcept
        {
            Edit("Add input", [&](ld::descriptor& D) { ld::input I; I.m_Id = D.m_NextId++; I.m_Name = std::format("Input {}", I.m_Id); D.m_Inputs.push_back(I); });
            m_Sel.m_Input = int(Desc()->m_Inputs.size()) - 1; m_Sel.m_bHeader = true; m_Sel.m_bExit = false;
        }
        void DeleteInput(int i) noexcept
        {
            Edit("Delete input", [&](ld::descriptor& D) { const auto Id = D.m_Inputs[i].m_Id; D.m_Inputs.erase(D.m_Inputs.begin() + i); std::erase(D.m_Columns, Id); for (auto& S : D.m_States) std::erase_if(S.m_Conditions, [&](auto& C) { return C.m_Input == Id; }); });
            m_Sel.m_Input = -1; m_Sel.m_bHeader = false;
        }
        // An existing input becomes a column at At / a column leaves the table (its conditions go with it: no hidden rules)
        void ShowColumn(std::uint32_t Id, int At) noexcept { Edit("Add column", [&](ld::descriptor& D) { D.m_Columns.insert(D.m_Columns.begin() + std::clamp(At, 0, int(D.m_Columns.size())), Id); }); }
        void HideColumn(std::uint32_t Id) noexcept
        {
            Edit("Remove column", [&](ld::descriptor& D) { std::erase(D.m_Columns, Id); for (auto& S : D.m_States) std::erase_if(S.m_Conditions, [&](auto& C) { return C.m_Input == Id; }); });
            m_Sel.m_Input = -1; m_Sel.m_bHeader = false;
        }
        // The menu that adds a column at At: an input not shown yet, or a new one
        void AddColumnMenu(int At) noexcept
        {
            auto* pD = Desc(); if (!pD) return;
            for (auto& In : pD->m_Inputs)
                if (std::find(pD->m_Columns.begin(), pD->m_Columns.end(), In.m_Id) == pD->m_Columns.end())
                    if (ImGui::MenuItem(In.m_Name.c_str())) { ShowColumn(In.m_Id, At); return; }
            if (pD->m_Columns.size() >= pD->m_Inputs.size()) ImGui::TextDisabled("Every input is in the table: add new ones in Input Watch");
        }
        // The columns: input indices of m_Columns (an id without its input is skipped)
        std::vector<int> Columns() const noexcept
        {
            std::vector<int> V; auto* pD = const_cast<session*>(this)->Desc(); if (!pD) return V;
            for (auto Id : pD->m_Columns) if (const int i = pD->FindInput(Id); i >= 0) V.push_back(i);
            return V;
        }


        void RenderConditions() noexcept
        {
            auto* pD = Desc(); if (!pD) { ImGui::TextDisabled("Nothing loaded."); return; }
            SyncInputs();
            const st::snapshot Snap = ShownSnapshot();
            const st::decision_trace* pT = m_Play != play::stopped ? Shown() : nullptr;
            // the winner: the run's active state; stopped, the top row whose conditions all hold
            int Winner = -1;
            if (pT) Winner = pD->FindState(pT->m_After);
            else for (int i = 0; i < int(m_Table.m_States.size()) && Winner < 0; ++i) { bool b = true; for (auto& C : m_Table.m_States[i].m_When) b &= C.m_Input < int(Snap.m_Values.size()) && st::CellHolds(C, Snap); if (b) Winner = i; }

            const auto Cols = Columns(); const int nIn = int(Cols.size());
            if (!ImGui::BeginTable("##conds", 3 + nIn, ImGuiTableFlags_Borders | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit)) return;
            ImGui::TableSetupScrollFreeze(2, 2);
            const auto ColW = [](const std::string& Header) { return std::max(90.0f, ImGui::CalcTextSize(Header.c_str()).x + 16); };
            ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, 100);
            ImGui::TableSetupColumn("Exit", ImGuiTableColumnFlags_WidthFixed, 115);
            for (int c = 0; c < nIn; ++c) { const auto& In = pD->m_Inputs[Cols[c]]; ImGui::TableSetupColumn(In.m_Name.c_str(), ImGuiTableColumnFlags_WidthFixed, ColW(In.m_Name + " (" + In.m_Unit + ")")); }
            ImGui::TableSetupColumn("##add", ImGuiTableColumnFlags_WidthFixed, 26);

            // the group row: which columns are conditions (on the inputs) and which are what the state sets (its outputs)
            ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
            ImGui::TableSetColumnIndex(2); ImGui::TextDisabled("Conditions");
            if (ImGui::IsItemHovered()) xeditor::hint::Draw({ "Conditions", "One column per input you add (a value a script returns); inputs no state tests stay out of the table (Input Watch lists them all). A cell tests its input: green while true, red while false. A state can win only when all its cells are green" });
            // headers: an input's header selects the input (Local Props shows it); right-click for add / delete
            ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
            ImGui::TableSetColumnIndex(1); ImGui::TableHeader("Exit");
            if (ImGui::IsItemHovered()) xeditor::hint::Draw({ "Exit", "When the state may be left for another that wins: any time, at the end of its length, or when a marker of its clip fires. Click a cell to edit it" });
            ImGui::TableSetColumnIndex(0); ImGui::TableHeader("State");
            if (ImGui::IsItemHovered()) xeditor::hint::Draw({ "State", "Each row is a state: the label of a set of conditions. The top row whose conditions all hold wins. Drag a label to reorder; right-click for more" });
            for (int c = 0; c < nIn; ++c)
            {
                const int ii = Cols[c]; auto& In = pD->m_Inputs[ii]; ImGui::TableSetColumnIndex(2 + c); ImGui::PushID(1000 + c);
                ImGui::TableHeader(In.m_Unit.empty() ? In.m_Name.c_str() : std::format("{} ({})", In.m_Name, In.m_Unit).c_str());
                if (ImGui::IsItemClicked()) { m_Sel.m_Input = ii; m_Sel.m_bHeader = true; m_Sel.m_bExit = false; }
                if (m_Sel.m_bHeader && m_Sel.m_Input == ii) ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), blue_v, 2.0f, ImDrawFlags_None, 2.0f);
                bool bDone = false;
                if (ImGui::BeginPopupContextItem("##hdr"))
                {
                    const auto Id = In.m_Id;
                    if (ImGui::BeginMenu("Add column before")) { AddColumnMenu(c); ImGui::EndMenu(); }
                    if (ImGui::BeginMenu("Add column after")) { AddColumnMenu(c + 1); ImGui::EndMenu(); }
                    if (ImGui::MenuItem("Remove from the table")) { HideColumn(Id); bDone = true; }
                    if (ImGui::IsItemHovered()) xeditor::hint::Draw({ "Remove from the table", "The column and its conditions go; the input stays (Input Watch)" });
                    if (!bDone && ImGui::MenuItem("Delete input")) { DeleteInput(ii); bDone = true; }
                    ImGui::EndPopup();
                }
                ImGui::PopID();
                if (bDone || Desc() != pD || int(Columns().size()) != nIn) break;
            }
            ImGui::TableSetColumnIndex(2 + nIn);
            if (ImGui::SmallButton("+##input")) ImGui::OpenPopup("##addcol");
            if (ImGui::IsItemHovered()) xeditor::hint::Draw({ "Add column", "Test another input of the Input Watch here (new inputs are made in the Input Watch)" });
            if (ImGui::BeginPopup("##addcol")) { AddColumnMenu(nIn); ImGui::EndPopup(); }

            for (int i = 0; i < int(pD->m_States.size()); ++i)
            {
                auto& S = pD->m_States[i];
                const st::row_trace* pR = pT && i < int(pT->m_Rows.size()) && pT->m_Rows[i].m_State == S.m_Id ? &pT->m_Rows[i] : nullptr;
                ImGui::TableNextRow(0, ImGui::GetFrameHeight()); ImGui::PushID(int(S.m_Id));
                if (i == Winner) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, green_v);
                ImVec2 Min, Max;

                // Exit
                ImGui::TableSetColumnIndex(1);
                const bool bExitSel = m_Sel.m_Row == i && m_Sel.m_bExit;
                if (CellArea("##exitcell", bExitSel, Min, Max)) SelectCell({ i, -1, true });
                if (bExitSel) { ImGui::SetCursorScreenPos(Min); ExitEditor(i); }
                else CellText(Min, ExitText(S), S.m_Exit == st::exit_kind::immediate ? IM_COL32(160, 160, 160, 255) : IM_COL32(230, 230, 230, 255));

                // the state's label: select, drag to reorder, right-click for more
                ImGui::TableSetColumnIndex(0);
                const bool bBlocked = pR && pR->m_Status == st::row_status::blocked;
                if (bBlocked) ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(240, 180, 60, 255));
                const bool bRowSel = m_Sel.m_Row == i && m_Sel.m_Input < 0 && !m_Sel.m_bExit;
                std::string Label = S.m_Name; if (pD->m_Initial == S.m_Id || (!pD->m_Initial && i == 0)) Label += "  (start)";
                if (i == Winner && pR && pR->m_Status == st::row_status::failed)       // active though its own cells fail: say why
                    Label += pT->m_bExitOpen || S.m_Exit == st::exit_kind::immediate ? "  (nothing matches: fallback)" : "  (held until its exit)";
                if (ImGui::Selectable(Label.c_str(), m_Sel.m_Row == i, 0, ImVec2(0, ImGui::GetFrameHeight()))) SelectCell({ i });
                if (bBlocked) { ImGui::PopStyleColor(); if (ImGui::IsItemHovered()) xeditor::hint::Draw({ "Waiting", pT->m_Reason == st::reason::wait_blend ? std::format("All its conditions hold; it waits for the switch into {} to finish blending (When Interrupting: Wait)", StateName(pT->m_Before)) : std::format("All its conditions hold, but {} has not reached its exit yet ({})", StateName(pT->m_Before), ExitText(pD->m_States[std::max(0, pD->FindState(pT->m_Before))])) }); }
                if (bRowSel) ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), blue_v, 2.0f, ImDrawFlags_None, 2.0f);
                if (ImGui::BeginDragDropSource()) { ImGui::SetDragDropPayload("LOCO_ROW", &i, sizeof(int)); ImGui::TextUnformatted(S.m_Name.c_str()); ImGui::EndDragDropSource(); }
                if (ImGui::BeginDragDropTarget()) { if (auto* pP = ImGui::AcceptDragDropPayload("LOCO_ROW")) { const int From = *static_cast<const int*>(pP->Data); ImGui::EndDragDropTarget(); ImGui::PopID(); MoveState(From, i); break; } ImGui::EndDragDropTarget(); }
                if (ImGui::BeginPopupContextItem("##row"))
                {
                    SelectCell({ i });
                    bool bDone = false;
                    if (ImGui::MenuItem("Add state above")) { AddState(i, nullptr); bDone = true; }
                    else if (ImGui::MenuItem("Add state below")) { AddState(i + 1, nullptr); bDone = true; }
                    else if (ImGui::MenuItem("Duplicate")) { const auto Copy = S; AddState(i + 1, &Copy); bDone = true; }
                    else if (ImGui::MenuItem("Delete")) { DeleteState(i); bDone = true; }
                    ImGui::Separator();
                    if (!bDone && ImGui::MenuItem("Start here", nullptr, pD->m_Initial == S.m_Id)) { const auto Id = S.m_Id; Edit("Start state", [&](ld::descriptor& D) { D.m_Initial = Id; }); bDone = true; }
                    if (!bDone && ImGui::MenuItem("Use when nothing matches", nullptr, pD->m_Fallback == S.m_Id)) { const auto Id = S.m_Id; Edit("Fallback state", [&](ld::descriptor& D) { D.m_Fallback = D.m_Fallback == Id ? 0 : Id; }); bDone = true; }
                    ImGui::EndPopup();
                    if (bDone) { ImGui::PopID(); break; }
                }

                // one cell per input: the condition on it (green while true, red while false), edited in the cell
                bool bChanged = false;
                for (int c = 0; c < nIn && !bChanged; ++c)
                {
                    ImGui::TableSetColumnIndex(2 + c); ImGui::PushID(c);
                    const int ii = Cols[c]; const auto& In = pD->m_Inputs[ii];
                    const int k = FindCond(S, In.m_Id);
                    if (k >= 0 && ii < int(Snap.m_Values.size()))
                    {
                        st::cell Cell{ ii, S.m_Conditions[k].m_Op, S.m_Conditions[k].m_A, S.m_Conditions[k].m_B };
                        ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, st::CellHolds(Cell, Snap) ? green_v : red_v);
                    }
                    const bool bSel = m_Sel.m_Row == i && m_Sel.m_Input == ii && !m_Sel.m_bHeader && !m_Sel.m_bExit;
                    if (CellArea("##cell", bSel, Min, Max)) SelectCell({ i, ii });
                    if (bSel) { ImGui::SetCursorScreenPos(Min); const auto nBefore = pD->m_States.size(); ConditionEditor(i, ii); bChanged = Desc() != pD || pD->m_States.size() != nBefore; }
                    else if (k >= 0) CellText(Min, CondText(S.m_Conditions[k], In));
                    ImGui::PopID();
                }
                ImGui::PopID();
                if (bChanged) break;
            }
            // the last row adds a state
            ImGui::TableNextRow(); ImGui::TableSetColumnIndex(0);
            if (ImGui::SmallButton("+ State")) AddState(int(pD->m_States.size()), nullptr);
            if (ImGui::IsItemHovered()) xeditor::hint::Draw({ "Add state", "A new state at the bottom (the lowest priority); drag its name to move it up" });
            ImGui::EndTable();
            if (pT && pT->m_Reason == st::reason::hold_no_match) ImGui::TextColored({ 1, 0.6f, 0.3f, 1 }, "No state's conditions hold: %s holds (right-click a state: Use when nothing matches).", StateName(pT->m_After).c_str());
        }

        //------------------------------------------------------------------------------------
        // Input Watch
        //------------------------------------------------------------------------------------
        void RenderInputWatch() noexcept
        {
            auto* pD = Desc(); if (!pD) return;
            SyncInputs();
            if (!ImGui::BeginTable("##watch", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) return;
            ImGui::TableSetupColumn("Override", ImGuiTableColumnFlags_WidthFixed, 60);
            ImGui::TableSetupColumn("Input");
            ImGui::TableSetupColumn("Value");
            ImGui::TableHeadersRow();
            for (int i = 0; i < int(pD->m_Inputs.size()); ++i)
            {
                auto& In = pD->m_Inputs[i]; ImGui::TableNextRow(); ImGui::PushID(i);
                ImGui::TableSetColumnIndex(0);
                bool bOv = m_Override[i] != 0;
                if (ImGui::Checkbox("##ov", &bOv)) { m_Override[i] = bOv; if (bOv) m_OverrideValue[i] = In.m_Default; }
                if (ImGui::IsItemHovered()) xeditor::hint::Draw({ "Override", "On: you set the value (this preview only, never saved). Off: the value the input's script returns" });
                ImGui::TableSetColumnIndex(1);
                const bool bInTable = std::find(pD->m_Columns.begin(), pD->m_Columns.end(), In.m_Id) != pD->m_Columns.end();
                if (!bInTable) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                if (ImGui::Selectable(In.m_Name.c_str(), m_Sel.m_bHeader && m_Sel.m_Input == i)) { m_Sel.m_Input = i; m_Sel.m_bHeader = true; m_Sel.m_bExit = false; }
                if (!bInTable) { ImGui::PopStyleColor(); if (ImGui::IsItemHovered()) xeditor::hint::Draw({ "Not in the table", "No state tests it yet. Right-click: Add to the table" }); }
                if (ImGui::BeginPopupContextItem("##in"))
                {
                    bool bDone = false; const auto Id = In.m_Id;
                    if (!bInTable && ImGui::MenuItem("Add to the table")) { ShowColumn(Id, int(pD->m_Columns.size())); bDone = true; }
                    if (bInTable && ImGui::MenuItem("Remove from the table")) { HideColumn(Id); bDone = true; }
                    if (!bDone && ImGui::MenuItem("Delete input")) { DeleteInput(i); bDone = true; }
                    ImGui::EndPopup();
                    if (bDone) { ImGui::PopID(); break; }
                }
                ImGui::TableSetColumnIndex(2);
                if (m_Override[i])
                {
                    ImGui::SetNextItemWidth(-1);
                    float& V = m_OverrideValue[i];
                    if (IsBool(In.m_Type)) { bool b = V != 0; if (ImGui::Checkbox("##v", &b)) V = b ? 1.0f : 0.0f; }
                    else if (In.m_Type == st::value_type::enumeration)
                    {
                        if (ImGui::BeginCombo("##v", ValueText(In.m_Type, In.m_Names, V).c_str()))
                        { for (int v = 0; v < int(In.m_Names.size()); ++v) if (ImGui::Selectable(In.m_Names[v].c_str(), int(V) == v)) V = float(v); ImGui::EndCombo(); }
                    }
                    else if (In.m_Type == st::value_type::integer) { int I = int(V); if (ImGui::DragInt("##v", &I, 0.1f)) V = float(I); }
                    else ImGui::DragFloat("##v", &V, 0.01f, 0, 0, In.m_Unit.empty() ? "%.2f" : ("%.2f " + In.m_Unit).c_str());
                }
                else
                {
                    const float V = InputValue(i);
                    ImGui::TextDisabled("%s", ValueText(In.m_Type, In.m_Names, V, In.m_Unit).c_str());
                    if (ImGui::IsItemHovered()) xeditor::hint::Draw({ "From its script", In.m_Function.empty() ? std::string("No function yet: its Default. Select the input to give it one") : std::string("The script runs in the game; this preview shows its Default. Override to try another value") });
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
            if (ImGui::SmallButton("+ Input")) AddInput();
            if (ImGui::IsItemHovered()) xeditor::hint::Draw({ "Add input", "A new input: a value a script function returns (a speed, an intent, a door's angle). Right-click it to add it to the table" });
        }

        //------------------------------------------------------------------------------------
        // Local Props: the selection's own fields (a state's, or an input's)
        //------------------------------------------------------------------------------------
        void OnLocalChange(xproperty::inspector&, const xproperty::ui::undo::cmd&) noexcept
        {
            const auto After = Snapshot();
            if (After != m_LocalBefore) (void)m_Undo.Execute(std::format("SnapshotEdit -Label {} -Before {} -After {}", xeditor::Quote("Local props"), xeditor::Quote(m_LocalBefore), xeditor::Quote(After)));
            m_Document.m_bDirty = true; m_LocalBound = { -2 }; BindDescriptorInspector();
        }
        void RenderLocalProps() noexcept
        {
            auto* pD = Desc(); if (!pD || pD->m_States.empty() && pD->m_Inputs.empty()) { ImGui::TextDisabled("Nothing selected."); return; }
            const bool bInput = m_Sel.m_bHeader && m_Sel.m_Input >= 0 && m_Sel.m_Input < int(pD->m_Inputs.size());
            if (!bInput && (m_Sel.m_Row < 0 || m_Sel.m_Row >= int(pD->m_States.size()))) { ImGui::TextDisabled("Nothing selected."); return; }
            const selection Key = bInput ? selection{ -1, m_Sel.m_Input, false, true } : selection{ m_Sel.m_Row };
            if (!(Key == m_LocalBound))
            {
                m_LocalBound = Key; m_LocalBefore = Snapshot();
                if (bInput) m_LocalInspector.BindObject(*xproperty::getObject(pD->m_Inputs[m_Sel.m_Input]), &pD->m_Inputs[m_Sel.m_Input]);
                else        m_LocalInspector.BindObject(*xproperty::getObject(pD->m_States[m_Sel.m_Row]), &pD->m_States[m_Sel.m_Row]);
                m_LocalInspector.m_Inspector.m_OnChangeEvent.m_Delegates.clear();
                m_LocalInspector.m_Inspector.m_OnChangeEvent.Register<&session::OnLocalChange>(*this);
            }
            ImGui::TextDisabled(bInput ? "Input: %s" : "State: %s", bInput ? pD->m_Inputs[m_Sel.m_Input].m_Name.c_str() : pD->m_States[m_Sel.m_Row].m_Name.c_str());
            m_LocalInspector.Show();
        }

        // The InterruptedBy property's value: the names of the states that may take over, a check per state in its drop-down
        void InterruptedByField() noexcept
        {
            auto* pD = Desc(); if (!pD || m_Sel.m_Row < 0 || m_Sel.m_Row >= int(pD->m_States.size())) return;
            auto& S = pD->m_States[m_Sel.m_Row];
            std::string Names; for (auto Id : S.m_BreakLock) Names += (Names.empty() ? "" : ", ") + StateName(Id);
            ImGui::SetNextItemWidth(-1);
            if (!ImGui::BeginCombo("##interrupt", Names.empty() ? "(none)" : Names.c_str())) return;
            for (auto& O : pD->m_States)
            {
                if (O.m_Id == S.m_Id) continue;
                bool b = std::find(S.m_BreakLock.begin(), S.m_BreakLock.end(), O.m_Id) != S.m_BreakLock.end();
                if (ImGui::Checkbox(O.m_Name.c_str(), &b))
                {
                    const int Row = m_Sel.m_Row; const auto Id = O.m_Id;
                    Edit("Interrupted by", [&](ld::descriptor& D) { auto& V = D.m_States[Row].m_BreakLock; if (b) V.push_back(Id); else std::erase(V, Id); });
                    break;
                }
            }
            ImGui::EndCombo();
        }

        //------------------------------------------------------------------------------------
        // Preview: the transport and the subject posed by the selected (stopped) or the active (running) state's clip
        //------------------------------------------------------------------------------------
        void SyncRefs() noexcept
        {
            auto* pD = Desc(); if (!pD) return;
            const std::uint64_t Want[3] = { pD->m_Preview.m_Instance.m_Value, pD->m_Skeleton.m_Instance.m_Value, pD->m_Package.m_Instance.m_Value };
            if (Want[0] == m_Loaded[0] && Want[1] == m_Loaded[1] && Want[2] == m_Loaded[2]) return;
            m_Preview.ReleaseMaterials();
            xresource::g_Mgr.ReleaseRef(m_GeomRef); xresource::g_Mgr.ReleaseRef(m_SkeletonRef); xresource::g_Mgr.ReleaseRef(m_PackageRef);
            m_GeomRef.clear(); m_SkeletonRef.clear(); m_PackageRef.clear();
            std::copy(Want, Want + 3, m_Loaded); m_PreviewNote.clear(); m_Tracks.clear(); m_Poses.clear();
            if (!Want[0]) { m_PreviewNote = "No Preview mesh: set the subject's Preview in the Descriptor panel."; return; }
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
            namespace pt = xeditor::play_transport;
            const pt::layout L;
            pt::SpeedLeftOfPair(m_Speed, xlioncore::game_time::kScaleSteps, L, "the run");
            pt::actions A;
            A.m_bBusy = false;
            A.m_WhyNotPlay = Desc() && !Desc()->m_States.empty() ? std::string{} : std::string("no states");
            A.m_pPlayHint = "Runs the states from the start state with the Input Watch values, as the game decides them";
            A.m_pStopHint = "Ends the run (the preview shows the selected state again)";
            A.m_pStepHint = "One decision tick (starting the run if needed)";
            A.m_Play   = [this] { Start(play::playing); };
            A.m_Stop   = [this] { Stop(); };
            A.m_Pause  = [this] { m_Play = play::paused; };
            A.m_Resume = [this] { m_Play = play::playing; m_iInspect = -1; };
            A.m_Step   = [this] { if (m_Play == play::stopped) Start(play::paused); m_Play = play::paused; m_iInspect = -1; Step(); };
            pt::Buttons(m_Play == play::stopped ? pt::state::Stopped : m_Play == play::playing ? pt::state::Playing : pt::state::Paused, A, L);
            ImGui::SameLine();
            if (m_Play == play::stopped) ImGui::TextDisabled("Stopped: showing %s", Desc() && m_Sel.m_Row < int(Desc()->m_States.size()) ? Desc()->m_States[m_Sel.m_Row].m_Name.c_str() : "-");
            else ImGui::TextDisabled("%s %.2f s%s", StateName(m_RT.m_Active).c_str(), m_RT.m_TimeInState, m_RT.m_bExitOpen ? "" : " (exit closed)");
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
                // which state and when: stopped = the selected state on its own clock; running = the active (or inspected) state's time
                auto* pD = Desc(); std::uint32_t Shows = 0; double T = 0;
                if (m_Play == play::stopped) { if (pD && m_Sel.m_Row < int(pD->m_States.size())) Shows = pD->m_States[m_Sel.m_Row].m_Id; T = double(m_ATr.m_Time) / tl::animation_ticks_per_second_v; }      // stopped: still, at the Timeline's playhead
                else
                {
                    const auto* pT = Shown(); Shows = m_iInspect >= 0 && pT ? pT->m_After : m_RT.m_Active; T = m_RT.m_TimeInState + m_ClipOffset;
                    if (m_iInspect >= 0 && pT) { T = 0; for (int k = m_iInspect; k >= 0 && m_Trace[k].m_After == Shows; --k) { T += tick_dt_v; if (m_Trace[k].m_Before != Shows) break; } }
                }
                auto* pP = Package(); const int c = ClipOf(Shows);
                if (pP && c >= 0 && pP->m_nBones == pSkeleton->getBones().size())
                {
                    auto& Clip = pP->getClips()[c]; const double Len = Clip.m_FPS > 0 ? double(Clip.m_nFrames) / Clip.m_FPS : 0;
                    const int si = pD ? pD->FindState(Shows) : -1; const bool bLoop = si < 0 || pD->m_States[si].m_bLoop || m_Play == play::stopped;
                    const float Time = float(Len > 0 ? (bLoop ? std::fmod(T, Len) : std::min(T, Len)) : 0);
                    // the state's local pose; a switch while running carries the previous motion on and fades it (inertialization)
                    const bool bRunning = m_Play != play::stopped && m_iInspect < 0;
                    const float Dt = float(double(m_Ticks - m_ShownTicks) * tick_dt_v);
                    SampleLocal(*pP, c, Time, m_NewPose);
                    if (!bRunning || m_nShown == 0 || m_Shown[0].count() != m_NewPose.count()) { m_Inert.m_bActive = false; m_XFade.m_bActive = false; m_nShown = 0; }
                    else if (Shows != m_ShownState && Dt > 0)
                    {
                        const float Blend = m_bBlendCut ? 0.0f : si >= 0 ? pD->m_States[si].BlendTime(m_ShownState) : 0.2f;
                        const bool bInterrupting = m_Inert.m_bActive || m_XFade.m_bActive;
                        m_XFade.m_bActive = false;
                        if (Blend > 0 && si >= 0 && pD->m_States[si].m_BlendHow == ld::blend_how::crossfade)
                        {   // the previous clip keeps playing and is mixed out; interrupting a blend (or no clip before): from the pose shown, frozen
                            m_Inert.m_bActive = false;
                            m_XFade.m_bActive = true; m_XFade.m_bFrozen = bInterrupting || m_ShownClip < 0; m_XFade.m_Frozen = m_Shown[0];
                            m_XFade.m_Clip = m_ShownClip; m_XFade.m_From = m_ShownTime; m_XFade.m_Elapsed = 0; m_XFade.m_Time = Blend;
                        }
                        else if (Blend > 0 && m_nShown >= 2) { SampleLocal(*pP, c, std::max(0.0f, Time - Dt), m_NewPrev); SampleLocal(*pP, c, std::max(0.0f, Time - 2 * Dt), m_NewPrev2); m_Inert.Start(m_Shown[0], m_Shown[1], m_NewPrev, m_NewPrev2, Dt, Blend * 0.25f); }     // the new source at the shown poses' instants
                        else m_Inert.m_bActive = false;
                    }
                    if (bRunning && Dt > 0) m_Inert.Apply(m_NewPose, Dt);
                    else if (bRunning && m_Inert.m_bActive) m_Inert.Apply(m_NewPose, 0);
                    if (bRunning && m_XFade.m_bActive)
                    {
                        m_XFade.m_Elapsed += Dt;
                        const float w = std::clamp(m_XFade.m_Elapsed / m_XFade.m_Time, 0.0f, 1.0f), sw = w * w * (3 - 2 * w);
                        if (!m_XFade.m_bFrozen) SampleLocal(*pP, m_XFade.m_Clip, m_XFade.m_From + m_XFade.m_Elapsed, m_XFade.m_Old);
                        const auto& Old = m_XFade.m_bFrozen ? m_XFade.m_Frozen : m_XFade.m_Old;
                        if (Old.count() == m_NewPose.count()) for (int b = 0; b < m_NewPose.count(); ++b) m_NewPose.set(b, xmath::transform3::fromBlend(Old.get(b), m_NewPose.get(b), sw));
                        if (w >= 1) m_XFade.m_bActive = false;
                    }
                    if (!bRunning || Dt > 0) { m_Shown[1] = m_Shown[0]; m_Shown[0] = m_NewPose; m_nShown = std::min(m_nShown + 1, 2); m_ShownTicks = m_Ticks; m_ShownState = Shows; m_ShownClip = c; m_ShownTime = Time; }
                    // to the model: one forward pass (parent before child)
                    { auto Bones = pSkeleton->getBones(); m_PoseWorlds.resize(Bones.size());
                      for (int b = 0; b < int(Bones.size()); ++b) { const auto L = m_NewPose.get(b).toMatrix(); m_PoseWorlds[b] = Bones[b].m_iParent < 0 ? L : m_PoseWorlds[Bones[b].m_iParent] * L; } }
                    // in place: the pose is centred on its bones' centroid (ground plane) so the subject stays in view whatever its clip travels
                    if (!m_PoseWorlds.empty())
                    {
                        float X = 0, Z = 0; for (auto& M : m_PoseWorlds) { const auto q = M.TransformPosition(xmath::fvec3(0, 0, 0)); X += q.m_X; Z += q.m_Z; }
                        const auto Back = xmath::fmat4::fromTranslation(xmath::fvec3(-X / m_PoseWorlds.size(), 0, -Z / m_PoseWorlds.size()));
                        for (auto& M : m_PoseWorlds) M = Back * M;
                    }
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
        // Debug: the run's history (read-only); scrub = the table shows that tick
        //------------------------------------------------------------------------------------
        void RenderTimeline() noexcept
        {
            auto* pD = Desc(); if (!pD || m_Sel.m_Row < 0 || m_Sel.m_Row >= int(pD->m_States.size())) { ImGui::TextDisabled("Select a state: its clip, events, exit and blend show here."); return; }
            const auto& S = pD->m_States[m_Sel.m_Row];
            if (ClipLength(S.m_Id) <= 0) { ImGui::TextDisabled("%s has no clip: pick one in Local Props.", S.m_Name.c_str()); return; }
            if (m_ATLRow != m_Sel.m_Row) { m_ATLRow = m_Sel.m_Row; m_ATL.m_bFramed = false; m_ATL.m_Selection.clear(); m_ATr.m_Time = 0; }
            m_ATL.m_View.m_TPS = tl::animation_ticks_per_second_v;      // as the animation editor: its time base, the frame grid at the clip's rate
            if (!m_ATL.m_bFramed) if (auto* pP = Package(); pP) if (const int c = ClipOf(S.m_Id); c >= 0) { m_ATL.m_View.m_RateNum = std::max(1, int(pP->getClips()[c].m_FPS)); m_ATL.m_View.m_RateDen = 1; }
            ImGui::TextDisabled("%s over its clip (seconds of the clip). Drag the exit or a blend's end; the events are the package's (its editor edits them).", S.m_Name.c_str());
            const float H = std::max(80.0f, ImGui::GetContentRegionAvail().y);
            if (const auto& Reply = tl::Draw(m_ATL, m_ATr, m_ADoc, m_ATypes, ImVec2(0, H)); !Reply.empty()) xeditor::LogConsole(Reply, xeditor::log_source::User);
        }

        void RenderDebug() noexcept
        {
            if (m_Trace.empty()) { ImGui::TextDisabled("The run's history appears here: press Play (or Step). Scrub it to see any tick's decision in the Conditions table."); return; }
            if (ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape)) m_iInspect = -1;
            const float H = std::max(80.0f, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 2);
            m_TL.m_HeaderWidth = 150; m_Tr.m_Time = (m_iInspect < 0 ? tl::tick(m_Trace.size()) : tl::tick(m_iInspect + 1)) * tl_per_tick_v;
            (void)tl::Draw(m_TL, m_Tr, m_Doc, m_Types, ImVec2(0, H));
            if (const auto* pT = Shown())
            {
                const int i = m_iInspect < 0 ? int(m_Trace.size()) - 1 : m_iInspect;
                ImGui::TextWrapped("%s tick %llu: %s -> %s (%s)%s%s%s", m_iInspect < 0 ? "Latest" : "Inspecting", (unsigned long long)pT->m_Tick, StateName(pT->m_Before).c_str(), StateName(pT->m_After).c_str(), st::ReasonName(pT->m_Reason),
                                   pT->m_Latched ? std::format(", latched: {}", StateName(pT->m_Latched)).c_str() : "", i >= 0 && i < int(m_Fired.size()) && !m_Fired[i].empty() ? ". Events: " : "", i >= 0 && i < int(m_Fired.size()) ? m_Fired[i].c_str() : "");
                if (m_iInspect >= 0) { ImGui::SameLine(); if (ImGui::SmallButton("Back to live")) m_iInspect = -1; }
            }
        }
    };

    inline std::string run_cmd::Query() noexcept
    {
        using xeditor::cmd_util::GetArg;
        auto* pD = m_S.Desc(); if (!pD) return "nothing loaded";
        m_S.SyncInputs();
        std::string A, B;
        switch (m_Kind)
        {
        case kind::input:
        {
            GetArg(m_Parser, m_hA, A); GetArg(m_Parser, m_hB, B);
            int i = -1; for (int c = 0; c < int(pD->m_Inputs.size()); ++c) if (pD->m_Inputs[c].m_Name == A) i = c;
            if (i < 0) return "LocoInput: no input named " + A;
            if (B == "off") { m_S.m_Override[i] = 0; return A + ": the script's value"; }
            m_S.m_Override[i] = 1; m_S.m_OverrideValue[i] = float(std::atof(B.c_str()));
            return std::format("{} = {:g} (overridden)", A, m_S.m_OverrideValue[i]);
        }
        case kind::step:
        {
            const int n = GetArg(m_Parser, m_hA, A) ? std::max(1, std::atoi(A.c_str())) : 1;
            if (m_S.m_Play == session::play::stopped) m_S.Start(session::play::paused);
            m_S.m_Play = session::play::paused; m_S.m_iInspect = -1;
            for (int k = 0; k < n; ++k) m_S.Step();
            return std::format("tick {}: {} ({:.2f} s, exit {}{}{}{})", m_S.m_Trace.size(), m_S.StateName(m_S.m_RT.m_Active), m_S.m_RT.m_TimeInState, m_S.m_RT.m_bExitOpen ? "open" : "closed", m_S.m_RT.m_BlendLeft > 0 ? std::format(", switch blend {:.2f} s left", m_S.m_RT.m_BlendLeft) : std::string{}, m_S.m_Inert.m_bActive ? std::format(", blending {:.2f} s", m_S.m_Inert.m_Elapsed) : m_S.m_XFade.m_bActive ? std::format(", crossfading {:.2f} of {:.2f} s", m_S.m_XFade.m_Elapsed, m_S.m_XFade.m_Time) : std::string{}, m_S.m_bInStep ? std::format(", clip from {:.2f} s (in step)", m_S.m_ClipOffset) : m_S.m_MatchError >= 0 ? std::format(", clip from {:.2f} s (pose matched, {:.1f} cm off)", m_S.m_ClipOffset, m_S.m_MatchError * 100) : std::string{});
        }
        case kind::trace:   return m_S.m_Trace.empty() ? "{}" : st::DecisionTraceJson(m_S.m_Table, m_S.m_Trace.back());
        case kind::rhythm:
        {
            auto* pD = m_S.Desc(); if (!pD) return "no descriptor";
            std::string Out;
            for (auto& S : pD->m_States)
            {
                const int c = m_S.ClipOf(S.m_Id); Out += std::format("{} (clip {}):", S.m_Name, c);
                for (auto& R : pD->m_Rhythms)
                {
                    const auto* pT = m_S.Track(c, R); Out += " " + R.m_Name + (pT ? std::format(" len {:.2f}{} down", pT->m_Length, pT->m_bLoop ? " loop" : "") : std::string(" (none)"));
                    if (pT) for (float d : pT->m_Down) Out += std::format(" {:.2f}", d);
                    Out += ";";
                }
                Out += " | ";
            }
            return Out;
        }
        case kind::exit:
        {
            std::string C, E; GetArg(m_Parser, m_hA, A); GetArg(m_Parser, m_hB, B); GetArg(m_Parser, m_hC, C); GetArg(m_Parser, m_hD, E);
            const int r = [&] { for (int k = 0; k < int(pD->m_States.size()); ++k) if (pD->m_States[k].m_Name == A) return k; return -1; }();
            if (r < 0) return "LocoExit: no state named " + A;
            std::uint32_t Rid = 0; if (!B.empty()) { for (auto& R : pD->m_Rhythms) if (R.m_Name == B) Rid = R.m_Id; if (!Rid) return "LocoExit: no rhythm channel named " + B; }
            m_S.Edit("Edit exit", [&](ld::descriptor& D)
            {
                auto& S = D.m_States[r]; S.m_ExitRhythm = Rid; S.m_ExitMarker = C;
                S.m_Exit = Rid || !C.empty() ? st::exit_kind::named : !E.empty() ? st::exit_kind::at_end : st::exit_kind::immediate;
                if (!E.empty()) S.m_Length = float(std::atof(E.c_str()));
            });
            m_S.ApplyEdits();       // the run decides on the edited table from its next tick
            return A + ": exit " + m_S.ExitText(m_S.Desc()->m_States[r]);
        }
        case kind::timeline:
        {
            if (GetArg(m_Parser, m_hA, A) && !A.empty())
            {
                std::uint64_t Rev = 0; std::vector<tl::text_op> Ops;
                if (!tl::FromText(A, Rev, Ops)) return "LocoTimeline: bad plan '" + A + "'";
                const auto Err = m_S.m_ADoc.Apply(Rev, Ops); return Err.empty() ? "applied" : "LocoTimeline: " + Err;
            }
            std::vector<tl::row_desc> Rows; m_S.m_ADoc.Rows(Rows);
            std::string Out = std::format("rev {}; ", m_S.m_ADoc.Revision());
            for (auto& R : Rows)
            {
                std::vector<tl::item> Items; m_S.m_ARows.Query(R, { nullptr, -(tl::tick(1) << 40), tl::tick(1) << 40, false }, Items);
                Out += std::format("row {} {}:", R.m_Id, R.m_Name);
                for (auto& I : Items) Out += I.m_Kind == tl::item_kind::key ? std::format(" key {} {} {}{}", I.m_Ref.m_Item, I.m_Seg.m_Start, I.m_Label, I.m_Caps & tl::caps::move ? " (drag)" : "")
                                                                            : std::format(" seg {} {}..{} {}{}", I.m_Ref.m_Item, I.m_Seg.m_Start, I.m_Seg.m_End, I.m_Label, I.m_Caps & tl::caps::trim ? " (trim)" : "");
                Out += " | ";
            }
            return Out;
        }
        case kind::stop:    m_S.Stop(); std::fill(m_S.m_Override.begin(), m_S.m_Override.end(), char(0)); return "stopped";
        case kind::restart: m_S.Start(session::play::paused); return "restarted: " + m_S.StateName(m_S.m_RT.m_Active);
        case kind::select:
        {
            std::string C; GetArg(m_Parser, m_hA, A); GetArg(m_Parser, m_hB, B); GetArg(m_Parser, m_hC, C);
            int r = -1, i = -1;
            for (int k = 0; k < int(pD->m_States.size()); ++k) if (pD->m_States[k].m_Name == A) r = k;
            for (int k = 0; k < int(pD->m_Inputs.size()); ++k) if (pD->m_Inputs[k].m_Name == B) i = k;
            if (!A.empty() && r < 0) return "LocoSelect: no state named " + A;
            if (!B.empty() && i < 0) return "LocoSelect: no input named " + B;
            if (r < 0) { if (i < 0) return "LocoSelect: name a state or an input"; m_S.m_Sel.m_Input = i; m_S.m_Sel.m_bHeader = true; m_S.m_Sel.m_bExit = false; return "selected input " + B; }
            m_S.m_Sel = { r, i, C == "1" && i < 0, false };
            return "selected " + A + (i >= 0 ? ", its condition on " + B : C == "1" ? ", its exit" : "");
        }
        }
        return {};
    }

    inline void author_doc::Rows(std::vector<tl::row_desc>& Out)
    {
        auto* pD = m_S.Desc(); if (!pD || m_S.m_Sel.m_Row < 0 || m_S.m_Sel.m_Row >= int(pD->m_States.size())) return;
        const auto& S = pD->m_States[m_S.m_Sel.m_Row];
        const auto Add = [&](std::uint64_t Id, std::string Name, ImU32 C) { tl::row_desc R; R.m_Id = Id; R.m_Type = 1; R.m_Name = std::move(Name); R.m_bToggles = false; R.m_Color = C; Out.push_back(R); };
        // (the animation editor's order: what is authored on top, then the clip's Events, the base clip at the bottom)
        Add(arow_blend, std::format("Blend In ({})", S.m_BlendHow == ld::blend_how::crossfade ? "crossfade" : "inertialize"), IM_COL32(160, 110, 210, 255));
        for (int k = 0; k < int(S.m_BlendFrom.size()); ++k) Add(arow_from + k, "  from " + (S.m_BlendFrom[k].m_From ? m_S.StateName(S.m_BlendFrom[k].m_From) : std::string("?")), IM_COL32(160, 110, 210, 255));
        if (S.m_Exit != st::exit_kind::immediate) Add(arow_exit, "Exit", IM_COL32(230, 170, 60, 255));
        const auto* pC = m_S.ClipEntry(S.m_Clip);
        Add(arow_events, std::format("Events ({})", pC ? pC->m_Ev.size() : 0), IM_COL32(220, 200, 90, 255));
        for (int k = 0; k < int(pD->m_Rhythms.size()); ++k) Add(arow_rhythm + k, pD->m_Rhythms[k].m_Name + " (generated)", IM_COL32(120, 170, 120, 255));
        Add(arow_clip, "Clip: " + m_S.ClipName(S.m_Clip), IM_COL32(150, 150, 160, 255));
    }
    inline void author_doc::PlaybackRange(tl::tick& A, tl::tick& B)
    {
        auto* pD = m_S.Desc(); A = 0; B = tl::animation_ticks_per_second_v;
        if (pD && m_S.m_Sel.m_Row >= 0 && m_S.m_Sel.m_Row < int(pD->m_States.size()))
        {   // the clip, and past it what the state reaches (an exit after a clip that holds its last frame, a long blend)
            const auto& S = pD->m_States[m_S.m_Sel.m_Row];
            double L = std::max<double>(m_S.ClipLength(S.m_Id), S.m_BlendIn); if (S.m_Exit == st::exit_kind::at_end) L = std::max<double>(L, S.m_Length);
            for (auto& E : S.m_BlendFrom) L = std::max<double>(L, E.m_Time);
            B = std::max<tl::tick>(1, tl::tick(std::llround(L * tl::animation_ticks_per_second_v)));
        }
    }
    // what the rows show of the selected state, hashed (m_TableRev is no use here: it moves every frame while the document is unsaved)
    inline std::uint64_t author_doc::Revision()
    {
        auto* pD = m_S.Desc(); std::uint64_t H = 1469598103934665603ull;
        const auto Mix = [&](std::uint64_t V) { H = (H ^ V) * 1099511628211ull; };
        Mix(std::uint64_t(m_S.m_Sel.m_Row + 1));
        if (pD && m_S.m_Sel.m_Row >= 0 && m_S.m_Sel.m_Row < int(pD->m_States.size()))
        {
            const auto& S = pD->m_States[m_S.m_Sel.m_Row];
            const auto F = [&](float f) { std::uint32_t u; std::memcpy(&u, &f, 4); Mix(u); };
            Mix(S.m_Id); Mix(S.m_Clip); Mix(std::uint64_t(S.m_Exit)); Mix(S.m_ExitRhythm); Mix(std::hash<std::string>{}(S.m_ExitMarker)); Mix(std::uint64_t(S.m_BlendHow)); F(S.m_Length); F(S.m_BlendIn);
            for (auto& E : S.m_BlendFrom) { Mix(E.m_From); F(E.m_Time); }
            Mix(pD->m_Rhythms.size()); Mix(m_S.ClipOf(S.m_Id));
        }
        return H & 0x7FFFFFFFFFFFFFFFull;     // (the text plan reads it back as a signed number)
    }
    inline std::string author_doc::Apply(std::uint64_t Rev, std::span<const tl::text_op> Ops)
    {
        auto* pD = m_S.Desc(); if (!pD || m_S.m_Sel.m_Row < 0 || m_S.m_Sel.m_Row >= int(pD->m_States.size())) return "select a state";
        if (Rev != Revision()) return "the state changed since: try again";
        const int Row = m_S.m_Sel.m_Row; const auto& S = pD->m_States[Row];
        constexpr double tps = double(tl::animation_ticks_per_second_v);
        for (auto& O : Ops)
        {
            const auto R = O.m_Ref.m_Row;
            const bool bOk = R == arow_exit ? S.m_Exit == st::exit_kind::at_end && O.m_Kind == 'k'
                           : R == arow_blend || (R >= arow_from && R < arow_from + S.m_BlendFrom.size()) ? O.m_Kind == 's' : false;
            if (!bOk) return "only the exit (at its end) and the blends are dragged here; the events are the package's";
        }
        m_S.Edit("Timeline edit", [&](ld::descriptor& D)
        {
            auto& X = D.m_States[Row];
            for (auto& O : Ops)
            {
                const auto R = O.m_Ref.m_Row; const float Len = float(double(std::max<tl::tick>(0, O.m_Seg.m_End - O.m_Seg.m_Start)) / tps);
                if (R == arow_exit)       X.m_Length = float(double(std::max<tl::tick>(0, O.m_Seg.m_Start)) / tps);
                else if (R == arow_blend) X.m_BlendIn = Len;
                else                      X.m_BlendFrom[std::size_t(R - arow_from)].m_Time = Len;
            }
        });
        m_S.ApplyEdits();
        return {};
    }
    inline void author_rows::Query(const tl::row_desc& R, const tl::query&, std::vector<tl::item>& Out)
    {
        auto* pD = m_S.Desc(); if (!pD || m_S.m_Sel.m_Row < 0 || m_S.m_Sel.m_Row >= int(pD->m_States.size())) return;
        const auto& S = pD->m_States[m_S.m_Sel.m_Row];
        constexpr double tps = double(tl::animation_ticks_per_second_v);
        const auto T = [&](double Seconds) { return tl::tick(std::llround(Seconds * tps)); };
        const auto Key = [&](std::uint64_t k, tl::tick At, std::string Label, std::uint32_t Caps, std::uint32_t C = 0) { tl::item I; I.m_Ref = { R.m_Id, k }; I.m_Kind = tl::item_kind::key; I.m_Seg = { At, At }; I.m_Caps = Caps; I.m_Label = std::move(Label); I.m_Color = C; Out.push_back(I); };
        const auto Seg = [&](std::uint64_t k, tl::tick A, tl::tick B, std::string Label, std::uint32_t Caps) { tl::item I; I.m_Ref = { R.m_Id, k }; I.m_Kind = tl::item_kind::segment; I.m_Seg = { A, B }; I.m_Caps = Caps; I.m_Label = std::move(Label); Out.push_back(I); };
        constexpr std::uint32_t exit_col_v = IM_COL32(230, 170, 60, 255);
        const bool bNamed = S.m_Exit == st::exit_kind::named;
        const auto* pC = m_S.ClipEntry(S.m_Clip);
        const int c = m_S.ClipOf(S.m_Id);
        if (R.m_Id == arow_clip) Seg(1, 0, T(m_S.ClipLength(S.m_Id)), m_S.ClipName(S.m_Clip) + (S.m_bLoop ? " (loops)" : ""), tl::caps::none);     // (the animation editor's base row)
        else if (R.m_Id == arow_events)
        {
            if (pC) for (int k = 0; k < int(pC->m_Ev.size()); ++k)
            {
                const auto& E = pC->m_Ev[k]; const bool bExit = bNamed && !S.m_ExitRhythm && E.m_Name == S.m_ExitMarker;
                const auto Label = std::format("{} ({}{})", E.m_Name, E.m_Kind, E.m_Bone.empty() ? "" : ", " + E.m_Bone);
                if (E.m_End >= E.m_Tick) Seg(k + 1, E.m_Tick, std::max(E.m_End, E.m_Tick + 1), Label, tl::caps::none); else Key(k + 1, E.m_Tick, Label, tl::caps::none, bExit ? exit_col_v : 0);
            }
        }
        else if (R.m_Id >= arow_rhythm && R.m_Id < arow_rhythm + pD->m_Rhythms.size())
        {
            const auto& Ch = pD->m_Rhythms[std::size_t(R.m_Id - arow_rhythm)]; const bool bExit = bNamed && S.m_ExitRhythm == Ch.m_Id;
            if (const auto* pT = m_S.Track(c, Ch)) for (int k = 0; k < int(pT->m_Down.size()); ++k) Key(k + 1, T(pT->m_Down[k]), bExit ? "touch-down: exit" : "touch-down", tl::caps::none, bExit ? exit_col_v : 0);
        }
        else if (R.m_Id == arow_exit)
        {
            if (S.m_Exit == st::exit_kind::at_end) Key(1, T(S.m_Length), std::format("exit at {:g} s", S.m_Length), tl::caps::move);
            else if (S.m_ExitRhythm) { if (const auto* pR = m_S.Rhythm(S.m_ExitRhythm)) if (const auto* pT = m_S.Track(c, *pR)) for (int k = 0; k < int(pT->m_Down.size()); ++k) Key(k + 1, T(pT->m_Down[k]), "on " + pR->m_Name + " touch-down", tl::caps::none); }
            else if (pC) { std::uint64_t k = 0; for (auto& E : pC->m_Ev) if (E.m_Name == S.m_ExitMarker) Key(++k, E.m_Tick, "on " + E.m_Name, tl::caps::none); }
        }
        else if (R.m_Id == arow_blend) Seg(1, 0, T(S.m_BlendIn), std::format("{:.2f} s", S.m_BlendIn), tl::caps::trim);
        else if (R.m_Id >= arow_from && R.m_Id < arow_from + S.m_BlendFrom.size()) { const auto& E = S.m_BlendFrom[std::size_t(R.m_Id - arow_from)]; Seg(1, 0, T(E.m_Time), std::format("{:.2f} s", E.m_Time), tl::caps::trim); }
    }

    inline void run_doc::Rows(std::vector<tl::row_desc>& Out)
    {
        if (auto* pD = m_S.Desc())
            for (int i = 0; i < int(pD->m_States.size()); ++i) { tl::row_desc R; R.m_Id = std::uint64_t(i) + 1; R.m_Type = 1; R.m_Name = pD->m_States[i].m_Name; R.m_bToggles = false; R.m_Color = IM_COL32(86, 132, 210, 255); Out.push_back(R); }
    }
    inline void run_doc::PlaybackRange(tl::tick& A, tl::tick& B) { A = 0; B = std::max<tl::tick>(tl_per_tick_v * 30, tl::tick(m_S.m_Trace.size()) * tl_per_tick_v); }
    inline std::uint64_t run_doc::Revision() { return m_S.m_TableRev * 1000003 + m_S.m_Trace.size(); }
    inline void run_doc::Seek(tl::tick T) { if (m_S.m_Play == session::play::playing) m_S.m_Play = session::play::paused; m_S.m_iInspect = int(std::clamp<tl::tick>(T / tl_per_tick_v - 1, 0, std::max<tl::tick>(0, tl::tick(m_S.m_Trace.size()) - 1))); }
    inline void run_rows::Query(const tl::row_desc& R, const tl::query&, std::vector<tl::item>& Out)
    {
        auto* pD = m_S.Desc(); if (!pD) return;
        const int iState = int(R.m_Id) - 1; if (iState < 0 || iState >= int(pD->m_States.size())) return;
        const std::uint32_t Id = pD->m_States[iState].m_Id;
        std::uint64_t n = 0;
        for (int k = 0; k < int(m_S.m_Trace.size()); )     // a bar while active; a mark where it was waiting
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
