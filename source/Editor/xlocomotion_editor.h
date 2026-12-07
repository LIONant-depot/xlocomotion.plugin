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
#include "../xlocomotion_motion.h"                                           // rhythm channels and pose match, the same code the game runs
#include "source/Tools/Editor/xeditor_bone_field.h"
#include "source/Tools/Editor/xeditor_resource_editor.h"                    // open_resource_editors: "Open in Visual Scripting"
#include "dependencies/xresource_pipeline_v2/source/editor/xresource_editor_commands_assets.h"   // CreateOrRestoreAsset: an input's new function
#include "plugins/xvisual_script.plugin/source/Module/xvisual_script_descriptor.h"             // the function stub an input gets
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
        float HeaderWidth(const tl::row_desc& R) override;
        void  Header(const tl::row_desc& R, tl::document&, const ImRect& Box) override;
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
        enum class kind { input, step, trace, restart, select, stop, rhythm, exit, timeline, open, add, del, blend, newinput, function, script, events, dup };
        session& m_S; kind m_Kind; const char* m_pHelp;
        xcmdline::parser::handle m_hA, m_hB, m_hC, m_hD, m_hE, m_hF;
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
            if (m_Kind == kind::open)  m_hA = m_Parser.addOption("State", "A sub-state: the table shown becomes its states; '..' one level up; none: the top table", false, 1);
            if (m_Kind == kind::add)   { m_hA = m_Parser.addOption("Name", "The new state's name (unique)", true, 1); m_hB = m_Parser.addOption("In", "The sub-state it goes inside (none: the table shown)", false, 1);
                                         m_hC = m_Parser.addOption("Pose", "clip | blend | sub (default clip); -Clip names a clip of the package", false, 1); m_hD = m_Parser.addOption("When", "Its conditions: \"Speed > 3; Move Intent == 1; Jump became_true; Speed between 1 2\"", false, 1);
                                         m_hE = m_Parser.addOption("Clip", "The clip it plays (by name)", false, 1); m_hF = m_Parser.addOption("BreakBy", "States (comma separated) that may interrupt it while its exit is closed", false, 1); }
            if (m_Kind == kind::del)   m_hA = m_Parser.addOption("State", "The state (and the states inside it)", true, 1);
            if (m_Kind == kind::blend) { m_hA = m_Parser.addOption("State", "A blend space state", true, 1); m_hB = m_Parser.addOption("AxisX", "The input on its X axis", false, 1); m_hC = m_Parser.addOption("AxisY", "The input on its Y axis ('none': a line)", false, 1);
                                         m_hD = m_Parser.addOption("Add", "A clip at a point: \"Walk_Left -1 0\"", false, 1); m_hE = m_Parser.addOption("Clear", "1: no points", false, 1); }
            if (m_Kind == kind::function) { m_hA = m_Parser.addOption("Input", "The input's name", true, 1); m_hB = m_Parser.addOption("Do", "new: give it a function (a stub returning its Default, a System writing it in the game) | open: open it in Visual Scripting; none: say which it has", false, 1); }
            if (m_Kind == kind::script) { m_hA = m_Parser.addOption("State", "The state's name", true, 1); m_hB = m_Parser.addOption("Event", "Enter | Exit | Update", true, 1); m_hC = m_Parser.addOption("Do", "add: a function for it in the Locomotion's script (made if none; a System on the Locomotion run when the event fired) | open: the script at that function | remove; none: say what it has", false, 1); m_hD = m_Parser.addOption("Writes", "With -Do new: the input the stub writes back to its Default (default: the first trigger or bool)", false, 1); }
            if (m_Kind == kind::newinput) { m_hA = m_Parser.addOption("Name", "The new input's name", true, 1); m_hB = m_Parser.addOption("Type", "Float (default) | Bool | Int", false, 1); }
            if (m_Kind == kind::events) m_hA = m_Parser.addOption("State", "The state whose clip's events to edit", true, 1);
            if (m_Kind == kind::dup)    m_hA = m_Parser.addOption("State", "The state to copy (with every state inside it)", true, 1);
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
        run_cmd m_CmdOpen   { m_Undo, *this, run_cmd::kind::open,    "LocoOpen",    "Shows a sub-state's own table in Conditions (the breadcrumb says where). Usage: LocoOpen -State Move / LocoOpen -State .. / LocoOpen (the top table); returns the path and the rows" };
        run_cmd m_CmdAdd    { m_Undo, *this, run_cmd::kind::add,     "LocoAdd",     "Adds a state at the bottom of a table (an undoable edit). Usage: LocoAdd -Name Walk [-In Move] [-Pose clip|blend|sub] [-Clip Walk_Forward] [-When \"Speed > 0.1; Move Intent == 1\"] [-BreakBy Fall]" };
        run_cmd m_CmdDel    { m_Undo, *this, run_cmd::kind::del,     "LocoDelete",  "Deletes a state and the states inside it (an undoable edit). Usage: LocoDelete -State Walk" };
        run_cmd m_CmdBlend  { m_Undo, *this, run_cmd::kind::blend,   "LocoBlend",   "A blend space state: sets its axes / adds clips at points (undoable), then lists its points and their weights at the Input Watch values. Usage: LocoBlend -State Walk [-AxisX DirX] [-AxisY DirZ] [-Add \"Walk_Left -1 0\"] [-Clear 1]" };
        run_cmd m_CmdFunc   { m_Undo, *this, run_cmd::kind::function, "LocoFunction", "An input's visual-script function: its name, or -Do new (a stub returning its Default whose System writes it into the Locomotion component in the game) / -Do open. Usage: LocoFunction -Input Speed [-Do new|open]" };
        run_cmd m_CmdScript { m_Undo, *this, run_cmd::kind::script,  "LocoScript",  "A state's function for an event in the Locomotion's one script (R233, R240): what it is and when it runs, or -Do add (a System on the Locomotion run when the event fired; the stub writes one input back to its Default) / open / remove. Usage: LocoScript -State Jump -Event Enter [-Do add|open|remove] [-Writes <input>]" };
        run_cmd m_CmdNewIn  { m_Undo, *this, run_cmd::kind::newinput, "LocoNewInput", "Adds an input (an undoable edit; it shows in Input Watch). Usage: LocoNewInput -Name DirX [-Type Float|Bool|Int]" };
        run_cmd m_CmdDup    { m_Undo, *this, run_cmd::kind::dup,     "LocoDuplicate", "Copies a state and every state inside it, below it in its table (an undoable edit; the row's context menu Duplicate). Usage: LocoDuplicate -State Move" };
        run_cmd m_CmdEvents { m_Undo, *this, run_cmd::kind::events,  "LocoEvents",  "Opens the package's editor at a state's clip, where its events are edited (the Timeline's Events row button). Usage: LocoEvents -State Stop" };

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
        std::map<int, xlocomotion::motion::clip_poses> m_Poses;           // clip -> each frame's grounded bone positions (+ trajectory: pose match)
        float                                       m_InStepAlike = 1;  // started in step: how alike the plant it chose lands (cosine, R244)
        float                                       m_InStepError = -1; // the in-step start's pose error, the bones' (m, RMS; R245: pose match wins only by a margin of the whole cost)
        float                                       m_MatchError = -1;  // the active state started pose matched: its error (m, RMS); -1: it did not
        std::function<void(xproperty::inspector&, const xproperty::type::object&, void*, std::string_view, const xproperty::any&, bool&)> m_OnDescCustom;
        std::string                                 m_PreviewNote;

        // the run (one evaluator: xanimation::state, the same the game runs)
        st::table                                   m_Table;
        st::machine                                 m_RT;               // the path (sub-states: one level per nested table)
        st::snapshot                                m_Snap;
        std::vector<std::vector<st::decision_trace>> m_Trace;           // per tick, one decision per level that decided
        std::vector<std::vector<std::uint32_t>>     m_Paths;            // per tick, the active path after it
        std::uint32_t                               m_Level = 0;        // the table the Conditions panel shows: a sub-state's id, 0 the top table
        double                                      m_Phase = 0;        // a blend space leaf: its clips' shared phase (cycles; its clock runs at the blend's length)
        xanimation::blend_space::smoother           m_Sm;               // a blend space leaf: its sample following the inputs (AxisSmoothing)
        std::uint32_t                               m_SmState = 0;      // the leaf m_Sm follows (0: none)
        int                                         m_PointSel = -1, m_PointDrag = -1; bool m_bSampleDrag = false; float m_DragX = 0, m_DragY = 0;      // the blend space canvas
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
                else if (Path.ends_with("BlendSpace")) { bHandled = true; BlendSpaceField(); }
                else if (Path.ends_with("SubStates")) { bHandled = true; SubStatesField(); }
                else if (Path.ends_with("Function")) { bHandled = true; FunctionField(); }
                else if (Path.ends_with("OnEnter")) { bHandled = true; ScriptField(script_event::enter); }
                else if (Path.ends_with("OnExit")) { bHandled = true; ScriptField(script_event::exit); }
                else if (Path.ends_with("OnUpdate")) { bHandled = true; ScriptField(script_event::update); }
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
            AddPanel("Conditions",  dock::left,        [this] { PublishOutline(); RenderConditions(); });
            AddPanel("Input Watch", dock::left_bottom, [this] { RenderInputWatch(); });
            AddPanel("Preview",     dock::center,      [this] { RenderPreview(); }, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            AddPanel("Descriptor",  dock::right,       [this] { m_DescriptorInspector.Show(); });
            AddPanel("Local Props", dock::right_bottom,      [this] { RenderLocalProps(); });
            AddPanel("Timeline",    dock::bottom_wide, [this] { RenderTimeline(); });
            AddPanel("Debug",       dock::bottom_wide, [this] { RenderDebug(); });
            m_ShowPanel = "Timeline";      // the bottom strip opens on the selected state's Timeline (Debug is the run's record)
            Stop();
        }
        ~session() override
        {
            m_Preview.Release();
            for (auto it = xvisual_script::Outlines().begin(); it != xvisual_script::Outlines().end(); ) it = it->second.m_pOwner == this ? xvisual_script::Outlines().erase(it) : std::next(it);
        }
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
            m_Trace.clear(); m_Paths.clear(); m_Snaps.clear(); m_Fired.clear(); m_iInspect = -1; m_Acc = 0; ++m_TableRev; m_Play = play::stopped; m_ClipOffset = 0; m_bInStep = false; m_MatchError = -1; m_bBlendCut = false; m_RT.SetBlend(0); m_XFade.m_bActive = false; m_Phase = 0; m_SmState = 0;
        }
        // the path's ids (root first)
        std::vector<std::uint32_t> PathIds() const { std::vector<std::uint32_t> V; for (auto& L : m_RT.m_Levels) V.push_back(L.m_Active); return V; }
        const st::runtime& LeafRT() const noexcept { static const st::runtime None; return m_RT.m_Levels.empty() ? None : m_RT.m_Levels.back(); }
        std::string PathText(const std::vector<std::uint32_t>& P) noexcept { std::string S; for (auto Id : P) S += (S.empty() ? "" : "/") + StateName(Id); return S.empty() ? "-" : S; }

        // The rows of the table shown (indices into the descriptor's states)
        std::vector<int> LevelRows() noexcept { auto* pD = Desc(); return pD ? pD->Rows(m_Level) : std::vector<int>{}; }
        // The columns, the start and the fallback of the table shown (the top table's, or the sub-state's own)
        std::vector<std::uint32_t>& ColumnIds(ld::descriptor& D) noexcept { const int p = m_Level ? D.FindState(m_Level) : -1; return p >= 0 ? D.m_States[std::size_t(p)].m_SubColumns : D.m_Columns; }
        std::uint32_t& InitialRef(ld::descriptor& D) noexcept { const int p = m_Level ? D.FindState(m_Level) : -1; return p >= 0 ? D.m_States[std::size_t(p)].m_SubInitial : D.m_Initial; }
        std::uint32_t& FallbackRef(ld::descriptor& D) noexcept { const int p = m_Level ? D.FindState(m_Level) : -1; return p >= 0 ? D.m_States[std::size_t(p)].m_SubFallback : D.m_Fallback; }
        // The table's start state: its own, else its top row
        std::uint32_t LevelInitial(ld::descriptor& D, std::uint32_t Level) noexcept
        {
            const int p = Level ? D.FindState(Level) : -1; const std::uint32_t I = p >= 0 ? D.m_States[std::size_t(p)].m_SubInitial : Level ? 0 : D.m_Initial;
            const auto R = D.Rows(Level); for (int i : R) if (D.m_States[std::size_t(i)].m_Id == I) return I;
            return R.empty() ? 0 : D.m_States[std::size_t(R.front())].m_Id;
        }
        // Show a table: the top one (0) or a sub-state's; the selection goes to its first row
        void OpenLevel(std::uint32_t Level) noexcept
        {
            auto* pD = Desc(); if (!pD) return;
            if (Level && (pD->FindState(Level) < 0 || pD->m_States[std::size_t(pD->FindState(Level))].m_Pose != ld::pose_kind::sub_states)) Level = 0;
            m_Level = Level; const auto R = pD->Rows(Level);
            m_Sel = { R.empty() ? -1 : R.front() }; m_LocalBound = { -2 };
        }
        // The breadcrumb's states (top first) down to the table shown
        std::vector<std::uint32_t> LevelChain() noexcept
        {
            std::vector<std::uint32_t> C; auto* pD = Desc(); if (!pD) return C;
            for (std::uint32_t L = m_Level; L && C.size() < 32; ) { C.insert(C.begin(), L); const int i = pD->FindState(L); L = i < 0 ? 0 : pD->m_States[std::size_t(i)].m_Parent; }
            return C;
        }
        // What a state shows when it is the one looked at: a sub-state descends its start states to the leaf that would play
        std::uint32_t LeafOf(std::uint32_t Id) noexcept
        {
            auto* pD = Desc(); if (!pD) return Id;
            for (int n = 0; n < 32; ++n) { const int i = pD->FindState(Id); if (i < 0 || pD->m_States[std::size_t(i)].m_Pose != ld::pose_kind::sub_states || pD->Rows(Id).empty()) break; Id = LevelInitial(*pD, Id); }
            return Id;
        }
        // The Input Watch values, by input index (what a blend space samples in the preview)
        std::vector<float> InputValues() noexcept { SyncInputs(); std::vector<float> V; for (int i = 0; i < int(m_Override.size()); ++i) V.push_back(InputValue(i)); return V; }
        // A blend space's clips (package indices) and weights at the values the preview runs on; the cycle length
        struct blend_now { std::vector<int> m_Clip; std::vector<float> m_W, m_Len; float m_Length = 0; int m_Main = -1; };
        blend_now BlendNow(const ld::state& S) noexcept
        {
            blend_now B; auto* pD = Desc(); auto* pP = Package(); if (!pD) return B;
            const bool bRun = m_Play != play::stopped && !m_Snaps.empty();
            if (bRun && m_SmState == S.m_Id && m_Sm.m_bSet) pD->BlendWeightsAt(S, m_Sm.m_At, B.m_W);      // (the run's smoothed sample, as in game)
            else pD->BlendWeights(S, bRun ? m_Snaps.back().m_Values : InputValues(), B.m_W);
            float Best = -1;
            for (std::size_t k = 0; k < S.m_Points.size(); ++k)
            {
                const auto N = ClipName(S.m_Points[k].m_Clip); const int c = pP && !N.empty() ? pP->findClipIndex(xstrtool::CRC32(N)) : -1;
                const float L = c >= 0 && pP->getClips()[c].m_FPS > 0 ? float(pP->getClips()[c].m_nFrames) / pP->getClips()[c].m_FPS : 0.0f;
                B.m_Clip.push_back(c); B.m_Len.push_back(L); if (c >= 0) B.m_Length += B.m_W[k] * L;
                if (c >= 0 && B.m_W[k] > Best) { Best = B.m_W[k]; B.m_Main = c; }
            }
            return B;
        }
        void Start(play P) noexcept { Stop(); m_Play = P; }

        // The table changed (an edit): the run keeps its state and time; the new table applies from the next decision (a revision boundary)
        void ApplyEdits() noexcept
        {
            auto* pD = Desc(); if (!pD) return;
            m_Table = pD->ToTable(); SyncInputs();
            if (m_Snap.m_Values.size() != m_Table.m_Inputs.size()) m_Snap.Init(m_Table);
            bool bPath = !m_RT.m_Levels.empty();        // the path still in the edited table (else: from the start)
            for (std::size_t k = 0; k < m_RT.m_Levels.size() && bPath; ++k) { const auto* p = m_RT.Level(m_Table, k); bPath = p && p->Find(m_RT.m_Levels[k].m_Active) >= 0; }
            if (!bPath) m_RT.Begin(m_Table);
            ++m_TableRev;
            if (m_Level && (pD->FindState(m_Level) < 0 || pD->m_States[std::size_t(pD->FindState(m_Level))].m_Pose != ld::pose_kind::sub_states)) OpenLevel(0);
            if (m_Sel.m_Row >= int(pD->m_States.size()) || (m_Sel.m_Row >= 0 && pD->m_States[std::size_t(m_Sel.m_Row)].m_Parent != m_Level)) { const auto R = pD->Rows(m_Level); m_Sel = { R.empty() ? -1 : R.front() }; }
            if (m_Sel.m_Input >= int(pD->m_Inputs.size())) m_Sel.m_Input = -1, m_Sel.m_bHeader = false;
            FollowStatePaths();
        }

        xanim_package::anim_package* Package() noexcept { return m_PackageRef.empty() ? nullptr : xresource::g_Mgr.getResource(m_PackageRef); }

        // The package's clips (stable id, name), read from its descriptor: what the clip picker lists, how an id becomes a clip
        struct clip_event { std::string m_Name; std::int64_t m_Tick = 0, m_End = -1; std::string m_Kind, m_Bone; };
        struct clip_entry { std::uint64_t m_Id; std::string m_Name; std::vector<std::string> m_Events; std::vector<clip_event> m_Ev; };
        std::vector<clip_entry>                     m_ClipList;
        std::uint64_t                               m_ClipListOf = ~0ull;
        std::wstring                                m_ClipListPath;         // the package's Descriptor.txt (the events are read from it)
        std::filesystem::file_time_type             m_ClipListTime{};
        std::chrono::steady_clock::time_point       m_ClipListNext{};
        const std::vector<clip_entry>& Clips() noexcept
        {
            auto* pD = Desc(); const std::uint64_t Pkg = pD ? pD->m_Package.m_Instance.m_Value : 0;
            if (Pkg == m_ClipListOf) return m_ClipList;
            m_ClipListOf = Pkg; m_ClipList.clear(); m_ClipListPath.clear();
            if (!Pkg) return m_ClipList;
            std::wstring Info;
            xresource::full_guid G; G.m_Instance = pD->m_Package.m_Instance; G.m_Type = pD->m_Package.m_Type;
            xresource_editor::g_LibMgr.getNodeInfo(m_Document.m_LibraryGuid, G, [&](xresource_editor::library_db::info_node& N) { Info = N.m_Path; });
            if (Info.empty()) return m_ClipList;
            m_ClipListPath = (std::filesystem::path(Info).parent_path() / L"Descriptor.txt").wstring();
            { std::error_code Er; m_ClipListTime = std::filesystem::last_write_time(m_ClipListPath, Er); }
            xanim_package_desc::descriptor PD; xproperty::settings::context C;
            if (PD.Serialize(true, m_ClipListPath, C)) return m_ClipList;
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
            if (pD->m_States[i].m_Pose == ld::pose_kind::blend_space) return BlendNow(pD->m_States[i]).m_Main;      // (a blend space: its heaviest clip now - events, rhythm, the timeline)
            if (pD->m_States[i].m_Pose == ld::pose_kind::sub_states) return -1;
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
            return &(m_Tracks[Key] = xlocomotion::motion::BakeRhythm(*pP, pSk->getBones(), c, b));
        }
        // A clip's frames as grounded bone positions (forward kinematics, the root's ground point removed): what pose match compares
        const xlocomotion::motion::clip_poses* ClipPoses(int c) noexcept
        {
            auto* pP = Package(); auto* pSk = m_SkeletonRef.empty() ? nullptr : xresource::g_Mgr.getResource(m_SkeletonRef);
            if (!pP || !pSk || c < 0 || pP->m_nBones != pSk->getBones().size()) return nullptr;
            if (auto it = m_Poses.find(c); it != m_Poses.end()) return &it->second;
            return &(m_Poses[c] = xlocomotion::motion::GroundedPoses(*pP, pSk->getBones(), c));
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
            const std::uint32_t Before = m_RT.Leaf(); const bool bWasBlending = LeafRT().m_BlendLeft > 0;
            const int bi0 = pD->FindState(Before); const bool bBlendBefore = bi0 >= 0 && pD->m_States[std::size_t(bi0)].m_Pose == ld::pose_kind::blend_space;
            // the leaf's clip time before this tick (a blend space: its heaviest clip at the shared phase)
            const auto ClipTime = [&](std::uint32_t Id, double TimeInState, double Phase) -> double
            {
                const int i = pD->FindState(Id); if (i < 0 || pD->m_States[std::size_t(i)].m_Pose != ld::pose_kind::blend_space) return TimeInState + m_ClipOffset;
                const auto B = BlendNow(pD->m_States[std::size_t(i)]); const int c = B.m_Main; float Lc = 0;
                for (std::size_t k = 0; k < B.m_Clip.size(); ++k) if (B.m_Clip[k] == c) Lc = B.m_Len[k];
                return (Phase - std::floor(Phase)) * Lc;
            };
            const double T0 = ClipTime(Before, LeafRT().m_TimeInState, m_Phase); const double Ph0 = m_Phase;
            m_Snaps.push_back(m_Snap);
            m_Trace.push_back(m_RT.Decide(m_Table, m_Snap, m_Trace.size() + 1));
            m_RT.Advance(m_Table, tick_dt_v); ++m_Ticks;
            m_Paths.push_back(PathIds());
            const std::uint32_t Leaf = m_RT.Leaf(); const int li = pD->FindState(Leaf);
            const bool bBlendLeaf = li >= 0 && pD->m_States[std::size_t(li)].m_Pose == ld::pose_kind::blend_space;
            if (bBlendLeaf)     // the sample follows the inputs over the state's AxisSmoothing (the game's RunStates does the same)
            {
                const auto& Sb = pD->m_States[std::size_t(li)];
                if (m_SmState != Leaf) { m_SmState = Leaf; m_Sm.Reset(); }
                m_Sm.Step(pD->BlendSample(Sb, m_Snap.m_Values), float(tick_dt_v), Sb.m_AxisSmoothing);
            }
            else m_SmState = 0;
            // entered a state: its clip starts at its start, or in step with a rhythm channel (the phase the previous clip had on it)
            if (Leaf != Before)
            {
                m_ClipOffset = 0; m_bInStep = false; m_MatchError = -1; m_Phase = 0; m_InStepAlike = 1; m_InStepError = -1;
                const int si = li;
                m_bBlendCut = si >= 0 && bWasBlending && pD->m_States[si].m_WhenInterrupting == ld::on_interrupt::cut;
                m_RT.SetBlend(si < 0 || m_bBlendCut ? 0 : pD->m_States[si].BlendTime(Before));     // the table's "wait" reads it
                const double Tb = T0 + (bBlendBefore ? 0.0 : tick_dt_v);
                if (const auto* pR = si >= 0 ? Rhythm(pD->m_States[si].m_StartInStep) : nullptr)
                    if (const auto *pOld = Track(ClipOf(Before), *pR), *pNew = Track(ClipOf(Leaf), *pR); pOld && pNew)
                        if (const float Ph = pOld->Phase(float(Tb)); Ph >= 0)
                            if (const float t = pNew->TimeInStep(Ph, pOld->Period(float(Tb)), 0, pOld->DownVelAt(float(Tb)), &m_InStepAlike); t >= 0) { m_ClipOffset = t; m_bInStep = true; }
                // R245: pose matched (the previous clip's pose at the switch and where it heads, searched in the new clip) when the state asks
                // for it, or when it fits the in-step start clearly better - the game's rule, xlocomotion::motion::ChooseStart
                if (const bool bPose = si >= 0 && pD->m_States[si].m_StartInStep == ld::start_pose_match_v; bPose || m_bInStep)
                    if (const auto *pOld = ClipPoses(ClipOf(Before)), *pNew = ClipPoses(ClipOf(Leaf)); pOld && pNew)
                    {
                        const int bi = pD->FindState(Before);
                        const auto Ch = xlocomotion::motion::ChooseStart(m_bInStep ? m_ClipOffset : -1.0f, bPose, pOld, Package()->getClips()[ClipOf(Before)].m_FPS, bi >= 0 && pD->m_States[bi].m_bLoop, Tb, pNew, Package()->getClips()[ClipOf(Leaf)].m_FPS, pD->m_States[si].m_bLoop);
                        m_InStepError = Ch.m_InStepError;
                        if (Ch.m_bPoseMatched) { m_ClipOffset = Ch.m_Time; m_MatchError = Ch.m_PoseError; m_bInStep = false; }
                    }
                if (bBlendLeaf)     // a blend space starts its shared phase where its heaviest clip would start
                {
                    const auto B = BlendNow(pD->m_States[std::size_t(li)]);
                    for (std::size_t k = 0; k < B.m_Clip.size(); ++k) if (B.m_Clip[k] == B.m_Main && B.m_Len[k] > 0) m_Phase = m_ClipOffset / B.m_Len[k];
                    m_ClipOffset = 0;
                }
            }
            else if (bBlendLeaf) { const auto B = BlendNow(pD->m_States[std::size_t(li)]); if (B.m_Length > 1e-4f) m_Phase += tick_dt_v / B.m_Length; }
            // the clip's events crossed this tick (on its own clock); a named exit of any state on the path opens on its marker
            std::string Fired;
            if (Leaf == Before)
                if (auto* pP = Package(); pP) if (const int c = ClipOf(Leaf); c >= 0)
                {
                    auto& Clip = pP->getClips()[c]; const double L = Clip.m_FPS > 0 ? double(Clip.m_nFrames) / Clip.m_FPS : 0;
                    const auto* pS = &pD->m_States[pD->FindState(Leaf)];
                    const double a = L > 0 && (pS->m_bLoop || bBlendLeaf) ? std::fmod(T0, L) : T0;
                    const double bb = a + (bBlendLeaf ? (m_Phase - Ph0) * L : tick_dt_v);      // (a blend space: the phase advanced, on this clip's length)
                    const auto Crossed = [&](double t) { return (t > a && t <= bb) || (L > 0 && bb > L && t > a - L && t <= bb - L); };
                    for (auto Id : m_RT.m_Levels.empty() ? std::vector<std::uint32_t>{} : PathIds())
                    {
                        const int k = pD->FindState(Id); if (k < 0) continue; const auto& X = pD->m_States[std::size_t(k)];
                        if (X.m_Exit != st::exit_kind::named) continue;
                        if (X.m_ExitRhythm && (pS->m_bLoop || bBlendLeaf)) m_RT.Rearm(m_Table, ld::ExitMarkerId(X));     // (a loop's touch-down is a moment, as in game)
                        if (X.m_ExitRhythm) { if (const auto* pR = Rhythm(X.m_ExitRhythm)) if (const auto* pT = Track(c, *pR)) for (std::size_t i = 0; i < pT->m_Down.size(); ++i) if (Crossed(pT->m_Down[i]))
                        {   // R244: only the touch-down that lands the way the next state's clip does (the switch tried on a copy says which state)
                            float Alike = 1; bool bLeave = true; std::string To;
                            if (!pT->m_DownVel.empty())
                            {
                                auto Dry = m_RT; Dry.Signal(m_Table, ld::ExitMarkerId(X)); Dry.Decide(m_Table, m_Snap, m_Trace.size() + 1);
                                if (Dry.Leaf() != Leaf) if (const auto* pN = Track(ClipOf(Dry.Leaf()), *pR)) { bLeave = pT->LeaveAt(i, *pN, &Alike); if (const int n = pD->FindState(Dry.Leaf()); n >= 0) To = pD->m_States[std::size_t(n)].m_Name; }
                            }
                            const int Deg = int(std::lround(std::acos(std::clamp(Alike, -1.0f, 1.0f)) * 57.2958f));
                            if (!bLeave) { Fired += std::format("{} touch-down passed ({} lands {} deg off; a later one lands closer) ", pR->m_Name, To, Deg); continue; }
                            m_RT.Signal(m_Table, ld::ExitMarkerId(X)); Fired += To.empty() ? pR->m_Name + " touch-down " : std::format("{} touch-down (lands {} deg off {}) ", pR->m_Name, Deg, To); break;
                        } }
                        else for (auto& E : pP->getClipEvents(c)) if (Crossed(E.m_Time) && E.m_NameHash == xstrtool::CRC32(X.m_ExitMarker)) { m_RT.Signal(m_Table, ld::MarkerId(X.m_ExitMarker)); Fired += X.m_ExitMarker + " "; }
                    }
                    for (auto& E : pP->getClipEvents(c)) if (Crossed(E.m_Time) && Fired.find(std::format("#{:08X}", E.m_NameHash)) == std::string::npos) { bool bNamed = false; for (auto Id : PathIds()) if (const int k = pD->FindState(Id); k >= 0 && E.m_NameHash == xstrtool::CRC32(pD->m_States[std::size_t(k)].m_ExitMarker)) bNamed = true; if (!bNamed) Fired += std::format("#{:08X} ", E.m_NameHash); }
                }
            m_Fired.push_back(Fired);
            m_Snap.Next();
            if (m_Trace.size() > 30 * 60) { m_Trace.erase(m_Trace.begin()); m_Paths.erase(m_Paths.begin()); m_Snaps.erase(m_Snaps.begin()); m_Fired.erase(m_Fired.begin()); if (m_iInspect > 0) --m_iInspect; }     // (one minute kept)
        }

        void Render() noexcept override
        {
            if (m_Document.isLoaded() && m_Document.m_bDirty) ApplyEdits();
            if (auto* p = Desc()) for (auto& R : p->m_Rhythms) if (!R.m_Id) { R.m_Id = p->m_NextId++; m_Document.m_bDirty = true; }   // a channel added in the panel gets its id
            if (const auto Now = std::chrono::steady_clock::now(); !m_ClipListPath.empty() && Now >= m_ClipListNext)
            {   // the package's editor saves the events: read them again when its Descriptor.txt changed (looked at once a second, here: no pointer into the list is held)
                m_ClipListNext = Now + std::chrono::seconds(1);
                std::error_code Er; if (std::filesystem::last_write_time(m_ClipListPath, Er) != m_ClipListTime) m_ClipListOf = ~0ull;
            }
            const float Dt = std::min(ImGui::GetIO().DeltaTime, 0.1f) * m_Speed;
            if (m_Play == play::playing && m_iInspect < 0)
            {
                m_Acc += Dt;
                for (int n = 0; m_Acc >= tick_dt_v && n < 8; ++n) { m_Acc -= tick_dt_v; Step(); }
            }
            descriptor_editor::Render();
        }

        int ShownTick() const noexcept { return m_Trace.empty() ? -1 : m_iInspect < 0 ? int(m_Trace.size()) - 1 : std::min(m_iInspect, int(m_Trace.size()) - 1); }
        // The shown tick's decision of the table shown (nullptr: that table did not decide then - not on the path, or a level above switched)
        const st::decision_trace* Shown() noexcept
        {
            const int t = ShownTick(); auto* pD = Desc(); if (t < 0 || !pD) return nullptr;
            for (auto& D : m_Trace[std::size_t(t)]) if (const int i = pD->FindState(D.m_Before); i >= 0 && pD->m_States[std::size_t(i)].m_Parent == m_Level) return &D;
            return nullptr;
        }
        // The shown tick's active path (the run's now when nothing was run yet)
        std::vector<std::uint32_t> ShownPath() noexcept { const int t = ShownTick(); return t < 0 ? PathIds() : m_Paths[std::size_t(t)]; }
        std::string StateName(std::uint32_t Id) noexcept { if (auto* pD = Desc()) if (const int i = pD->FindState(Id); i >= 0) return pD->m_States[i].m_Name; return "-"; }
        std::string InputName(std::uint32_t Id) noexcept { if (auto* pD = Desc()) if (const int i = pD->FindInput(Id); i >= 0) return pD->m_Inputs[std::size_t(i)].m_Name; return "-"; }
        // The (nested) table a state is a row of
        static const st::table* TableOf(const st::table& T, std::uint32_t Id) noexcept
        {
            for (auto& S : T.m_States) { if (S.m_Id == Id) return &T; if (!S.m_Sub.empty()) if (const auto* p = TableOf(S.m_Sub.front(), Id)) return p; }
            return nullptr;
        }
        // A blend space state's weights now, in words: ", blend Walk_Forward 0.50 Walk_Left 0.50" (empty: not a blend space)
        std::string BlendWords(std::uint32_t Id) noexcept
        {
            auto* pD = Desc(); const int i = pD ? pD->FindState(Id) : -1;
            if (i < 0 || pD->m_States[std::size_t(i)].m_Pose != ld::pose_kind::blend_space) return {};
            const auto& S = pD->m_States[std::size_t(i)]; const auto B = BlendNow(S); std::string W = ", blend";
            for (std::size_t k = 0; k < S.m_Points.size() && k < B.m_W.size(); ++k) if (B.m_W[k] >= 1e-3f) W += std::format(" {} {:.2f}", ClipName(S.m_Points[k].m_Clip), B.m_W[k]);
            return W;
        }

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
            const std::uint32_t Level = pCopy ? pCopy->m_Parent : m_Level;      // (a copy goes beside its original)
            Edit(pCopy ? "Duplicate state" : "Add state", [&](ld::descriptor& D)
            {
                if (!pCopy) { ld::state S; S.m_Id = D.m_NextId++; S.m_Name = std::format("State {}", S.m_Id); S.m_Parent = Level; D.m_States.insert(D.m_States.begin() + std::clamp(At, 0, int(D.m_States.size())), S); return; }
                // a duplicate copies the state and every state inside it (new ids); what they say of each other moves to the copies, what they
                // say of states outside stays
                std::unordered_map<std::uint32_t, std::uint32_t> Map{ { pCopy->m_Id, D.m_NextId++ } };
                std::vector<ld::state> Inside;      // (in the descriptor's order: each table keeps its rows' order)
                for (bool bMore = true; bMore; ) { bMore = false; for (auto& S : D.m_States) if (Map.count(S.m_Parent) && !Map.count(S.m_Id)) { Map[S.m_Id] = D.m_NextId++; bMore = true; } }
                for (auto& S : D.m_States) if (S.m_Id != pCopy->m_Id && Map.count(S.m_Id)) Inside.push_back(S);
                const auto M = [&](std::uint32_t Id) { const auto it = Map.find(Id); return it == Map.end() ? Id : it->second; };
                const auto Remap = [&](ld::state& S)
                {
                    S.m_Id = M(S.m_Id); S.m_Parent = M(S.m_Parent); S.m_SubInitial = M(S.m_SubInitial); S.m_SubFallback = M(S.m_SubFallback);
                    for (auto& B : S.m_BreakLock) B = M(B);
                    for (auto& E : S.m_BlendFrom) E.m_From = M(E.m_From);
                };
                ld::state Top = *pCopy; Remap(Top); Top.m_Parent = Level; Top.m_Name += " copy";
                for (auto& S : Inside) Remap(S);
                const auto Pos = D.m_States.begin() + std::clamp(At, 0, int(D.m_States.size()));
                Inside.insert(Inside.begin(), Top); D.m_States.insert(Pos, Inside.begin(), Inside.end());
            });
            m_Sel = { std::clamp(At, 0, int(Desc()->m_States.size()) - 1) };
        }
        // At the bottom of the table shown (the lowest priority)
        int LevelEnd() noexcept { const auto R = LevelRows(); auto* pD = Desc(); return R.empty() ? (pD ? int(pD->m_States.size()) : 0) : R.back() + 1; }
        void DeleteState(int Row) noexcept
        {
            Edit("Delete state", [&](ld::descriptor& D)
            {
                std::vector<std::uint32_t> Gone{ D.m_States[Row].m_Id };          // it and every state inside it
                for (std::size_t k = 0; k < Gone.size(); ++k) for (auto& S : D.m_States) if (S.m_Parent == Gone[k]) Gone.push_back(S.m_Id);
                std::erase_if(D.m_States, [&](auto& S) { return std::find(Gone.begin(), Gone.end(), S.m_Id) != Gone.end(); });
                for (auto Id : Gone)
                {
                    for (auto& S : D.m_States) { std::erase(S.m_BreakLock, Id); if (S.m_SubInitial == Id) S.m_SubInitial = 0; if (S.m_SubFallback == Id) S.m_SubFallback = 0; std::erase_if(S.m_BlendFrom, [&](auto& E) { return E.m_From == Id; }); }
                    if (D.m_Initial == Id) D.m_Initial = 0; if (D.m_Fallback == Id) D.m_Fallback = 0;
                }
            });
            const auto R = LevelRows(); int Sel = -1; for (int i : R) if (i < Row) Sel = i;
            m_Sel = { Sel >= 0 ? Sel : R.empty() ? -1 : R.front() };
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
            Edit("Delete input", [&](ld::descriptor& D) { const auto Id = D.m_Inputs[i].m_Id; D.m_Inputs.erase(D.m_Inputs.begin() + i); std::erase(D.m_Columns, Id);
                for (auto& S : D.m_States) { std::erase(S.m_SubColumns, Id); std::erase_if(S.m_Conditions, [&](auto& C) { return C.m_Input == Id; }); if (S.m_AxisX == Id) S.m_AxisX = 0; if (S.m_AxisY == Id) S.m_AxisY = 0; } });
            m_Sel.m_Input = -1; m_Sel.m_bHeader = false;
        }
        // An existing input becomes a column of the table shown at At / a column leaves it (its conditions in this table go with it: no hidden rules)
        void ShowColumn(std::uint32_t Id, int At) noexcept { Edit("Add column", [&](ld::descriptor& D) { auto& C = ColumnIds(D); C.insert(C.begin() + std::clamp(At, 0, int(C.size())), Id); }); }
        void HideColumn(std::uint32_t Id) noexcept
        {
            const std::uint32_t Level = m_Level;
            Edit("Remove column", [&](ld::descriptor& D) { std::erase(ColumnIds(D), Id); for (auto& S : D.m_States) if (S.m_Parent == Level) std::erase_if(S.m_Conditions, [&](auto& C) { return C.m_Input == Id; }); });
            m_Sel.m_Input = -1; m_Sel.m_bHeader = false;
        }
        bool InTable(std::uint32_t InputId) noexcept { auto* pD = Desc(); if (!pD) return false; const auto& C = ColumnIds(*pD); return std::find(C.begin(), C.end(), InputId) != C.end(); }
        // The menu that adds a column at At: an input not shown yet, or a new one
        void AddColumnMenu(int At) noexcept
        {
            auto* pD = Desc(); if (!pD) return;
            for (auto& In : pD->m_Inputs)
                if (!InTable(In.m_Id))
                    if (ImGui::MenuItem(In.m_Name.c_str())) { ShowColumn(In.m_Id, At); return; }
            if (ColumnIds(*pD).size() >= pD->m_Inputs.size()) ImGui::TextDisabled("Every input is in the table: add new ones in Input Watch");
        }
        // The columns of the table shown: input indices (an id without its input is skipped)
        std::vector<int> Columns() noexcept
        {
            std::vector<int> V; auto* pD = Desc(); if (!pD) return V;
            for (auto Id : ColumnIds(*pD)) if (const int i = pD->FindInput(Id); i >= 0) V.push_back(i);
            return V;
        }

        // The breadcrumb over the table: where the table shown is (the top table > a sub-state > ...); click to go up
        void RenderBreadcrumb() noexcept
        {
            auto* pD = Desc(); if (!pD) return;
            const auto Chain = LevelChain(); const auto Path = m_Play != play::stopped ? ShownPath() : std::vector<std::uint32_t>{};
            if (Chain.empty()) { ImGui::TextDisabled("Top table"); if (ImGui::IsItemHovered()) xeditor::hint::Draw({ "Sub-states", "A state whose Pose is Sub-states has its own table: double-click its row to open it here" }); return; }
            if (ImGui::SmallButton("Top")) { OpenLevel(0); return; }
            for (std::size_t k = 0; k < Chain.size(); ++k)
            {
                ImGui::SameLine(0, 4); ImGui::TextDisabled(">"); ImGui::SameLine(0, 4);
                const bool bLive = std::find(Path.begin(), Path.end(), Chain[k]) != Path.end();
                if (bLive) ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(120, 220, 140, 255));
                ImGui::PushID(int(k));
                const bool bClick = k + 1 < Chain.size() ? ImGui::SmallButton(StateName(Chain[k]).c_str()) : (ImGui::TextUnformatted(StateName(Chain[k]).c_str()), false);
                ImGui::PopID();
                if (bLive) ImGui::PopStyleColor();
                if (bClick) { OpenLevel(Chain[k]); return; }
            }
            ImGui::SameLine(); ImGui::TextDisabled("(its states: entering %s enters its start state)", StateName(Chain.back()).c_str());
        }

        void RenderConditions() noexcept
        {
            auto* pD = Desc(); if (!pD) { ImGui::TextDisabled("Nothing loaded."); return; }
            SyncInputs();
            const st::snapshot Snap = ShownSnapshot();
            const st::decision_trace* pT = m_Play != play::stopped ? Shown() : nullptr;
            // the winner: the run's active state; stopped, the top row whose conditions all hold
            RenderBreadcrumb();
            const auto LRows = LevelRows();
            // the winner: the run's state in this table (on the active path); stopped, the top row whose conditions all hold
            int Winner = -1;
            if (m_Play != play::stopped) { for (auto Id : ShownPath()) for (int i : LRows) if (pD->m_States[std::size_t(i)].m_Id == Id) Winner = i; }
            else for (int i : LRows)
            {
                if (Winner >= 0) break;
                bool b = true; for (auto& C : pD->m_States[std::size_t(i)].m_Conditions) if (const int ii = pD->FindInput(C.m_Input); ii >= 0 && ii < int(Snap.m_Values.size())) b &= st::CellHolds({ ii, C.m_Op, C.m_A, C.m_B }, Snap);
                if (b) Winner = i;
            }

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

            const std::uint32_t LevelStart = LevelInitial(*pD, m_Level); const std::uint32_t LevelFallback = FallbackRef(*pD);
            const auto LivePath = m_Play != play::stopped ? ShownPath() : std::vector<std::uint32_t>{};
            for (int kRow = 0; kRow < int(LRows.size()); ++kRow)
            {
                const int i = LRows[std::size_t(kRow)];
                auto& S = pD->m_States[i];
                const st::row_trace* pR = pT && kRow < int(pT->m_Rows.size()) && pT->m_Rows[kRow].m_State == S.m_Id ? &pT->m_Rows[kRow] : nullptr;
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
                std::string Label = S.m_Name; if (LevelStart == S.m_Id) Label += "  (start)";
                const bool bSub = S.m_Pose == ld::pose_kind::sub_states;
                if (bSub)       // a sub-state: what is inside, and while running which of its states is active
                {
                    const auto Kids = pD->Rows(S.m_Id); std::uint32_t Now = 0;
                    for (std::size_t k = 0; k + 1 < LivePath.size(); ++k) if (LivePath[k] == S.m_Id) Now = LivePath[k + 1];
                    Label += Now ? "  > " + StateName(Now) : std::format("  > {} states", Kids.size());
                }
                else if (S.m_Pose == ld::pose_kind::blend_space) Label += "  (blend)";
                if (i == Winner && pR && pR->m_Status == st::row_status::failed)       // active though its own cells fail: say why
                    Label += pT->m_bExitOpen || S.m_Exit == st::exit_kind::immediate ? "  (nothing matches: fallback)" : "  (held until its exit)";
                if (ImGui::Selectable(Label.c_str(), m_Sel.m_Row == i, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(0, ImGui::GetFrameHeight()))) SelectCell({ i });
                if (bSub && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { const auto Id = S.m_Id; ImGui::PopStyleColor(bBlocked ? 1 : 0); ImGui::PopID(); ImGui::EndTable(); OpenLevel(Id); return; }
                if (bSub && ImGui::IsItemHovered() && !bBlocked) xeditor::hint::Draw({ "Sub-states", std::format("{} has its own table of states. Double-click to open it (the breadcrumb above brings you back)", S.m_Name) });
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
                    if (!bDone && ImGui::MenuItem("Start here", nullptr, LevelStart == S.m_Id)) { const auto Id = S.m_Id; Edit("Start state", [&](ld::descriptor& D) { InitialRef(D) = Id; }); bDone = true; }
                    if (!bDone && ImGui::MenuItem("Use when nothing matches", nullptr, LevelFallback == S.m_Id)) { const auto Id = S.m_Id; Edit("Fallback state", [&](ld::descriptor& D) { auto& F = FallbackRef(D); F = F == Id ? 0 : Id; }); bDone = true; }
                    if (!bDone && bSub && ImGui::MenuItem("Open its states")) { const auto Id = S.m_Id; ImGui::EndPopup(); ImGui::PopID(); ImGui::EndTable(); OpenLevel(Id); return; }
                    if (!bDone && !bSub && ImGui::MenuItem("Make it a sub-state")) { const int Row = i; Edit("Make sub-states", [&](ld::descriptor& D)
                    {
                        auto& P = D.m_States[Row]; ld::state C; C.m_Id = D.m_NextId++; C.m_Name = P.m_Name + " 1"; C.m_Parent = P.m_Id;
                        C.m_Pose = P.m_Pose; C.m_Clip = P.m_Clip; C.m_bLoop = P.m_bLoop; C.m_Points = P.m_Points; C.m_AxisX = P.m_AxisX; C.m_AxisY = P.m_AxisY;
                        P.m_Pose = ld::pose_kind::sub_states; D.m_States.insert(D.m_States.begin() + Row + 1, C);
                    }); bDone = true; }
                    if (ImGui::IsItemHovered()) xeditor::hint::Draw({ "Make it a sub-state", "It gets its own table of states (open it with a double-click); what it played moves into its first state" });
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
            if (ImGui::SmallButton("+ State")) AddState(LevelEnd(), nullptr);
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
                const bool bInTable = InTable(In.m_Id);
                if (!bInTable) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                if (ImGui::Selectable(In.m_Name.c_str(), m_Sel.m_bHeader && m_Sel.m_Input == i)) { m_Sel.m_Input = i; m_Sel.m_bHeader = true; m_Sel.m_bExit = false; }
                if (!bInTable) { ImGui::PopStyleColor(); if (ImGui::IsItemHovered()) xeditor::hint::Draw({ "Not in the table", "No state tests it yet. Right-click: Add to the table" }); }
                if (ImGui::BeginPopupContextItem("##in"))
                {
                    bool bDone = false; const auto Id = In.m_Id;
                    if (!bInTable && ImGui::MenuItem("Add to the table")) { ShowColumn(Id, int(ColumnIds(*pD).size())); bDone = true; }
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

        //------------------------------------------------------------------------------------
        // An input IS a visual-script function returning its value (design "Inputs and conditions (T)"): Local Props shows it with
        // "Open in Visual Scripting", or makes a stub: a VisualScript returning the input's Default whose System writes it every frame
        // into the Locomotion component (Out Member In("<input>")), so the game's States read it
        //------------------------------------------------------------------------------------
        std::string m_FunctionNote;
        // The function's resource name and its descriptor file ("" when the library does not have it)
        std::pair<std::string, std::wstring> FunctionInfo(const ld::input& In) noexcept { return ScriptInfo(In.m_Function); }
        std::pair<std::string, std::wstring> ScriptInfo(const ld::visual_script_ref& Ref) noexcept
        {
            std::pair<std::string, std::wstring> R; if (Ref.empty()) return R;
            xresource::full_guid G; G.m_Instance = Ref.m_Instance; G.m_Type = Ref.m_Type;
            xresource_editor::g_LibMgr.getNodeInfo(m_Document.m_LibraryGuid, G, [&](xresource_editor::library_db::info_node& N) { R.first = N.m_Info.m_Name; R.second = (std::filesystem::path(N.m_Path).parent_path() / L"Descriptor.txt").wstring(); });
            return R;
        }
        std::string OpenFunction(int i) noexcept
        {
            auto* pD = Desc(); if (!pD || i < 0 || i >= int(pD->m_Inputs.size()) || pD->m_Inputs[std::size_t(i)].m_Function.empty()) return "the input has no function";
            return OpenScript(pD->m_Inputs[std::size_t(i)].m_Function);
        }
        std::string OpenScript(const ld::visual_script_ref& F) noexcept
        {
            if (F.empty()) return "no script";
            xresource::full_guid G; G.m_Instance = F.m_Instance; G.m_Type = F.m_Type;
            return OpenEditor(G) ? std::string{} : "its editor did not open";
        }
        // Another resource's editor (opened, or brought to the front); nullptr: it did not open
        xeditor::resource_editor* OpenEditor(xresource::full_guid G) noexcept
        {
            auto* pHost = xeditor::host::current(); auto* pEditors = pHost ? pHost->find<xeditor::open_resource_editors>() : nullptr;
            if (!pEditors) return nullptr;
            auto Library = xeditor::open_resource_editors::FindLibraryOf(G); if (Library.empty()) Library = m_Document.m_LibraryGuid;
            auto* p = pEditors->Open(G, Library);
            return p && p->isLoaded() ? p : nullptr;
        }
        // A clip's events are the package's: its editor opens at that clip (its SelectClip command), where they are edited
        std::string OpenClipEvents(std::uint64_t Clip) noexcept
        {
            auto* pD = Desc(); if (!pD || !pD->m_Package.m_Instance.m_Value) return "no package";
            const auto Name = ClipName(Clip); if (Name.empty()) return "the state has no clip";
            xresource::full_guid G; G.m_Instance = pD->m_Package.m_Instance; G.m_Type = pD->m_Package.m_Type;
            auto* p = OpenEditor(G); if (!p) return "the package's editor did not open";
            auto R = xeditor::host::current()->run_on(p->getUndo(), "SelectClip -Name \"" + Name + "\"");
            return R.starts_with("SelectClip: selected") ? std::string{} : R;
        }
        // A new function for input i: the stub (returns the Default), bound as a System on the Locomotion component; the input then names it
        std::string NewFunction(int i) noexcept
        {
            auto* pD = Desc(); if (!pD || i < 0 || i >= int(pD->m_Inputs.size())) return "no such input";
            const auto In = pD->m_Inputs[std::size_t(i)];
            if (!In.m_Function.empty()) return "the input has a function already";
            if (In.m_Type == st::value_type::enumeration || In.m_Type == st::value_type::trigger) return "ponytail: a function stub for Bool, Int and Float inputs only";
            const char* pType = In.m_Type == st::value_type::boolean ? "bool" : In.m_Type == st::value_type::integer ? "int" : "float";
            xresource::instance_guid G; xvisual_script::descriptor V;
            if (auto E = NewScript(In.m_Name, "", In.m_Name + " (input)", V, G); !E.empty()) return E;
            V.m_System.m_Name = "Loco " + In.m_Name;
            StubWritingInput(V, In, pType, In.m_Default);
            if (auto E = WriteScript(V, G); !E.empty()) return E;
            Edit("New input function", [&](ld::descriptor& D) { D.m_Inputs[std::size_t(i)].m_Function.m_Instance = G; });
            return {};
        }
        // A new VisualScript next to the Locomotion: the resource (named RscName) and a descriptor bound as a System on the Locomotion
        // component; the caller fills the graph, then WriteScript. FnName from Base + Suffix (unique: the generated headers share one folder)
        std::string NewScript(const std::string& Base, const char* pSuffix, const std::string& RscName, xvisual_script::descriptor& V, xresource::instance_guid& Out) noexcept
        {
            xresource::full_guid G; G.m_Instance = xresource::instance_guid::GenerateGUIDCopy(); G.m_Type = xvisual_script::type_guid_v;
            std::string Id; for (char c : Base) if (std::isalnum(static_cast<unsigned char>(c))) Id += c;
            if (Id.empty() || std::isdigit(static_cast<unsigned char>(Id[0]))) Id = "Loco" + Id;
            xresource::full_guid Parent{};
            xresource_editor::g_LibMgr.getInfo(m_Document.m_LibraryGuid, m_Document.m_Guid, [&](const xresource_pipeline::info& I) { if (!I.m_RscLinks.empty()) Parent = I.m_RscLinks.front(); });
            xresource_editor::commands::CreateOrRestoreAsset(m_Document.m_LibraryGuid, G, Parent, RscName);
            V = {}; V.m_Name = std::format("Loco{}{}_{:04X}", Id, pSuffix, (G.m_Instance.m_Value >> 1) & 0xFFFF); V.m_Namespace = "xvs_generated";
            V.m_System.m_Guid = xresource::instance_guid::GenerateGUIDCopy().m_Value;
            V.m_System.m_Component = "xlioncore::locomotion"; V.m_System.m_Include = "dependencies/xLIONCore/src/transform/xlioncore_locomotion.h"; V.m_System.m_ComponentName = "Locomotion";
            Out = G.m_Instance;
            return {};
        }
        // The stub graph: one constant (Value) written into the input In of the Locomotion component
        template<typename T_FN> void StubWritingInput(T_FN& V, const ld::input& In, const char* pType, float Value) noexcept
        {
            V.m_Out = { { "Value", pType } };
            const std::string Lit = In.m_Type == st::value_type::boolean ? (Value != 0 ? "true" : "false") : In.m_Type == st::value_type::integer ? std::to_string(int(Value)) : std::format("{:g}", Value);
            V.m_Nodes.push_back({ 1, "Default", xvisual_script::op_const_v, 1, 0, 0, {}, pType, Lit, {}, {}, {}, 0, 0 });
            V.m_Result = { { "Value", 1, "Value" } };
            V.m_System.m_Out = { { "Value", std::format("In(XLOCO_INPUT({}))", In.m_Name), pType == std::string("float") ? "" : "float", "" } };
        }
        std::string WriteScript(xvisual_script::descriptor& V, xresource::instance_guid G) noexcept
        {
            ld::visual_script_ref Ref; Ref.m_Instance = G;
            const auto Path = ScriptInfo(Ref).second; if (Path.empty()) return "the script could not be made";
            xproperty::settings::context C;
            if (auto Err = V.Serialize(false, Path, C); Err) return "the script's descriptor could not be written";
            { xvisual_script::descriptor Back; xproperty::settings::context C2; if (auto Err = Back.Serialize(true, Path, C2); Err || Back.m_Functions.size() != V.m_Functions.size() || Back.m_System.m_Out.size() != V.m_System.m_Out.size()) return "the script's descriptor does not read back"; }
            xresource::full_guid F; F.m_Instance = G; F.m_Type = xvisual_script::type_guid_v;
            xresource_editor::g_LibMgr.MakeDescriptorDirty(m_Document.m_LibraryGuid, F);
            return {};
        }

        //------------------------------------------------------------------------------------
        // A state's scripts (R233, R239, R240): the Locomotion owns ONE Visual Script (its Script); a state's OnEnter / OnExit / OnUpdate is a
        // function in it, For "<state path> <event>" (Ground/Stop OnEnter), whose System on the Locomotion component runs when the event fired
        // (When C.Entered / C.Exited / C.IsIn). Nothing is stored on the state: the script says which states and events it has
        //------------------------------------------------------------------------------------
        enum class script_event { enter, exit, update };
        static constexpr const char* ScriptEventName(script_event E) noexcept { return E == script_event::enter ? "OnEnter" : E == script_event::exit ? "OnExit" : "OnUpdate"; }
        std::string StatePath(std::uint32_t Id) noexcept      // the state's path from the top table (Ground/Move/Run), as the game's events name it
        {
            auto* pD = Desc(); std::string P; if (!pD) return P;
            for (int Guard = 0; Id && Guard < 64; ++Guard)
            {
                const ld::state* pS = nullptr; for (auto& S : pD->m_States) if (S.m_Id == Id) pS = &S;
                if (!pS) break; P = P.empty() ? pS->m_Name : pS->m_Name + "/" + P; Id = pS->m_Parent;
            }
            return P;
        }
        std::string ScriptFor(std::uint32_t Id, script_event E) noexcept { return StatePath(Id) + " " + ScriptEventName(E); }
        // which input a new state function writes (the stub): the first trigger or bool (a request to consume), else the first input
        int StubInput(const ld::descriptor& D) const noexcept
        {
            for (int k = 0; k < int(D.m_Inputs.size()); ++k) if (D.m_Inputs[std::size_t(k)].m_Type == st::value_type::trigger || D.m_Inputs[std::size_t(k)].m_Type == st::value_type::boolean) return k;
            return D.m_Inputs.empty() ? -1 : 0;
        }
        // the Locomotion's script as its file says (read again when the file changes)
        std::wstring m_ScriptPath; std::filesystem::file_time_type m_ScriptTime{}; std::unique_ptr<xvisual_script::descriptor> m_pScript;
        const xvisual_script::descriptor* Script() noexcept
        {
            auto* pD = Desc(); if (!pD || pD->m_Script.empty()) return nullptr;
            const auto Path = ScriptInfo(pD->m_Script).second; if (Path.empty()) return nullptr;
            std::error_code Ec; const auto T = std::filesystem::last_write_time(Path, Ec);
            if (Path != m_ScriptPath || T != m_ScriptTime)
            {
                m_ScriptPath = Path; m_ScriptTime = T; m_pScript = std::make_unique<xvisual_script::descriptor>(); xproperty::settings::context C;
                if (m_pScript->Serialize(true, Path, C)) m_pScript.reset();
            }
            return m_pScript.get();
        }
        std::string ScriptName() noexcept { auto* pD = Desc(); return pD && !pD->m_Script.empty() ? ScriptInfo(pD->m_Script).first : std::string{}; }
        // Changes the Locomotion's script (made first when it has none: next to it, named after it); an open editor of the script saves first
        // and reads the file back after (ponytail: its undo history does not know about this change)
        std::string EditScript(const std::function<std::string(xvisual_script::descriptor&)>& Fn) noexcept
        {
            if (!Desc()) return "no descriptor";
            if (Desc()->m_Script.empty())
            {
                std::string Loco; xresource_editor::g_LibMgr.getNodeInfo(m_Document.m_LibraryGuid, m_Document.m_Guid, [&](xresource_editor::library_db::info_node& N) { Loco = N.m_Info.m_Name; });
                xresource::instance_guid G; xvisual_script::descriptor V;
                if (auto E = NewScript(Loco, "", (Loco.empty() ? std::string("Locomotion") : Loco) + " (script)", V, G); !E.empty()) return E;
                V.m_Name.clear(); V.m_System = {};      // (no first function: the states' functions go in Functions)
                if (auto E = WriteScript(V, G); !E.empty()) return E;
                Edit("Make the Locomotion's script", [&](ld::descriptor& D) { D.m_Script.m_Instance = G; });
            }
            const auto Ref = Desc()->m_Script;
            xresource::full_guid G; G.m_Instance = Ref.m_Instance; G.m_Type = xvisual_script::type_guid_v;
            auto* pHost = xeditor::host::current(); auto* pEditors = pHost ? pHost->find<xeditor::open_resource_editors>() : nullptr;
            auto* pOpen = pEditors ? pEditors->Find(G) : nullptr;
            if (pOpen && pOpen->HasPendingChanges()) pOpen->SaveChanges();
            const auto Path = ScriptInfo(Ref).second; if (Path.empty()) return "the Locomotion's script is not in the library";
            auto V = std::make_unique<xvisual_script::descriptor>(); xproperty::settings::context C;
            if (V->Serialize(true, Path, C)) return "the Locomotion's script could not be read";
            if (auto E = Fn(*V); !E.empty()) return E;
            if (auto E = WriteScript(*V, Ref.m_Instance); !E.empty()) return E;
            if (pOpen) (void)pOpen->getDocument().Load();
            m_ScriptPath.clear();
            return {};
        }
        std::string AddStateScript(int r, script_event E, int Writes = -1) noexcept     // Writes: the input the stub writes (-1: StubInput)
        {
            auto* pD = Desc(); if (!pD || r < 0 || r >= int(pD->m_States.size())) return "no such state";
            const auto S = pD->m_States[std::size_t(r)];
            const auto For = ScriptFor(S.m_Id, E);
            if (auto* pS = Script(); pS && pS->FindFor(For) != std::string::npos) return For + " is in the script already";
            const int i = Writes >= 0 ? Writes : StubInput(*pD); if (i < 0) return "the table has no input for a script to write (add one in Input Watch)";
            const auto In = pD->m_Inputs[std::size_t(i)];
            const char* pType = In.m_Type == st::value_type::boolean ? "bool" : In.m_Type == st::value_type::integer ? "int" : "float";
            const auto Path = StatePath(S.m_Id);
            return EditScript([&](xvisual_script::descriptor& V) -> std::string
            {
                xvisual_script::function_entry F; F.m_For = For;
                std::string Id; for (char c : S.m_Name) if (std::isalnum(static_cast<unsigned char>(c))) Id += c;
                if (Id.empty() || std::isdigit(static_cast<unsigned char>(Id[0]))) Id = "State" + Id;
                F.m_Name = std::format("Loco{}{}_{:04X}{:X}", Id, ScriptEventName(E), (Desc()->m_Script.m_Instance.m_Value >> 1) & 0xFFFF, S.m_Id);     // (unique: the generated headers share one folder)
                F.m_System.m_Name = std::format("Loco {} {}", S.m_Name, ScriptEventName(E)); F.m_System.m_Guid = xresource::instance_guid::GenerateGUIDCopy().m_Value;
                F.m_System.m_Component = "xlioncore::locomotion"; F.m_System.m_Include = "dependencies/xLIONCore/src/transform/xlioncore_locomotion.h"; F.m_System.m_ComponentName = "Locomotion";
                F.m_System.m_When = std::format("C.{}(XLOCO_INPUT({}))", E == script_event::enter ? "Entered" : E == script_event::exit ? "Exited" : "IsIn", Path);
                StubWritingInput(F, In, pType, In.m_Default);
                V.m_Functions.push_back(std::move(F));
                return {};
            });
        }
        // A state renamed or moved into another sub-state: its functions follow it - their For and their System's When name the state's path,
        // and the script finds a state's function by it. Looked at when the states' names or parents changed (an undo too: it moves them back)
        std::uint64_t m_PathsHash = 0; std::unordered_map<std::uint32_t, std::string> m_PathsSeen;
        void FollowStatePaths() noexcept
        {
            auto* pD = Desc(); if (!pD) return;
            std::uint64_t H = 1469598103934665603ull; const auto Mix = [&](std::uint64_t V) { H = (H ^ V) * 1099511628211ull; };
            for (auto& S : pD->m_States) { Mix(S.m_Id); Mix(S.m_Parent); Mix(std::hash<std::string>{}(S.m_Name)); }
            if (H == m_PathsHash) return;
            m_PathsHash = H;
            std::unordered_map<std::uint32_t, std::string> Now; for (auto& S : pD->m_States) Now[S.m_Id] = StatePath(S.m_Id);
            std::unordered_map<std::string, std::string> Moved;     // old path -> new
            for (auto& [Id, P] : Now) if (auto it = m_PathsSeen.find(Id); it != m_PathsSeen.end() && it->second != P) Moved[it->second] = P;
            m_PathsSeen = std::move(Now);
            if (Moved.empty() || pD->m_Script.empty()) return;
            const auto Target = [&](const std::string& For) { const auto s = For.rfind(' '); return s == std::string::npos ? Moved.end() : Moved.find(For.substr(0, s)); };
            const auto* pS = Script(); if (!pS) return;
            bool bAny = false; for (std::size_t k = 0; k < pS->FunctionCount(); ++k) bAny |= Target(pS->Entry(k).m_For) != Moved.end();
            if (!bAny) return;
            m_ScriptNote = EditScript([&](xvisual_script::descriptor& V) -> std::string
            {
                for (std::size_t k = 0; k < V.FunctionCount(); ++k)
                {
                    auto E = V.Entry(k); const auto it = Target(E.m_For); if (it == Moved.end()) continue;
                    const auto Leaf = [](const std::string& P) { return P.substr(P.rfind('/') + 1); };      // (npos + 1 = 0: the whole path)
                    const auto Ev = E.m_For.substr(E.m_For.rfind(' '));                                       // " OnEnter"
                    const auto Old = "XLOCO_INPUT(" + it->first + ")", New = "XLOCO_INPUT(" + it->second + ")";
                    if (const auto p = E.m_System.m_When.find(Old); p != std::string::npos) E.m_System.m_When.replace(p, Old.size(), New);
                    if (E.m_System.m_Name == "Loco " + Leaf(it->first) + Ev) E.m_System.m_Name = "Loco " + Leaf(it->second) + Ev;
                    E.m_For = it->second + Ev;
                    V.SetEntry(k, E);
                }
                return {};
            });
        }
        std::string RemoveStateScript(int r, script_event E) noexcept
        {
            auto* pD = Desc(); if (!pD || r < 0 || r >= int(pD->m_States.size())) return "no such state";
            const auto For = ScriptFor(pD->m_States[std::size_t(r)].m_Id, E);
            return EditScript([&](xvisual_script::descriptor& V) -> std::string
            {
                const auto k = V.FindFor(For); if (k == std::string::npos) return For + " is not in the script";
                if (k == 0) V.m_Name.clear(); else V.m_Functions.erase(V.m_Functions.begin() + std::ptrdiff_t(k - 1));
                return {};
            });
        }
        // The script's editor draws the Locomotion's states as its tree (R241): every frame this editor is open, the states' paths and how to add
        // or remove a function from there ("Ground/Stop OnEnter"); never saved, the script's editor reads it while it is here
        std::string m_OutlineRoot;
        void PublishOutline() noexcept
        {
            auto* pD = Desc(); if (!pD || pD->m_Script.empty()) return;
            if (m_OutlineRoot.empty()) xresource_editor::g_LibMgr.getNodeInfo(m_Document.m_LibraryGuid, m_Document.m_Guid, [&](xresource_editor::library_db::info_node& N) { m_OutlineRoot = N.m_Info.m_Name; });
            auto& O = xvisual_script::Outlines()[pD->m_Script.m_Instance.m_Value];
            if (O.m_pOwner != this)
            {
                O.m_pOwner = this; O.m_Events = { "OnEnter", "OnExit", "OnUpdate" };
                O.m_Add    = [this](const std::string& For) { return ForEvent(For, true); };
                O.m_Remove = [this](const std::string& For) { return ForEvent(For, false); };
            }
            O.m_Root = m_OutlineRoot.empty() ? std::string("Locomotion") : m_OutlineRoot;
            O.m_Paths.clear(); for (const auto& S : pD->m_States) O.m_Paths.push_back(StatePath(S.m_Id));
        }
        std::string ForEvent(const std::string& For, bool bAdd) noexcept      // "Ground/Stop OnEnter": add or remove that state's function
        {
            auto* pD = Desc(); if (!pD) return "no descriptor";
            const auto s = For.rfind(' '); if (s == std::string::npos) return "not a state's function: " + For;
            const auto Path = For.substr(0, s), Ev = For.substr(s + 1);
            int r = -1; for (int i = 0; i < int(pD->m_States.size()); ++i) if (StatePath(pD->m_States[std::size_t(i)].m_Id) == Path) r = i;
            if (r < 0) return "no state " + Path;
            const auto E = Ev == "OnEnter" ? script_event::enter : Ev == "OnExit" ? script_event::exit : Ev == "OnUpdate" ? script_event::update : script_event(-1);
            if (int(E) < 0) return "no event " + Ev;
            return bAdd ? AddStateScript(r, E) : RemoveStateScript(r, E);
        }
        std::string OpenStateScript(int r, script_event E) noexcept
        {
            auto* pD = Desc(); if (!pD || r < 0 || r >= int(pD->m_States.size())) return "no such state";
            if (pD->m_Script.empty()) return "the Locomotion has no script";
            PublishOutline();
            xvisual_script::OpenAt()[pD->m_Script.m_Instance.m_Value] = ScriptFor(pD->m_States[std::size_t(r)].m_Id, E);     // (its editor shows that function)
            return OpenScript(pD->m_Script);
        }
        std::string m_ScriptNote;
        void ScriptField(script_event E) noexcept
        {
            auto* pD = Desc(); if (!pD || m_Sel.m_Row < 0 || m_Sel.m_Row >= int(pD->m_States.size())) return;
            const int r = m_Sel.m_Row; const auto S = pD->m_States[std::size_t(r)];
            const auto For = ScriptFor(S.m_Id, E);
            const auto* pScript = Script(); const auto k = pScript ? pScript->FindFor(For) : std::string::npos;
            const char* pWhen = E == script_event::enter ? "when the table switches into" : E == script_event::exit ? "when the table switches out of" : "every frame in";
            ImGui::PushID(int(E));
            if (k == std::string::npos)
            {
                if (ImGui::Button("Add", ImVec2(-1, 0))) m_ScriptNote = AddStateScript(r, E);
                if (ImGui::IsItemHovered()) xeditor::hint::Draw({ "Add", std::format("Adds \"{}\" to the Locomotion's script ({}): a function the game runs {} {}. It starts by setting an input back to its Default (a trigger consumed); edit it in Visual Scripting",
                    For, pD->m_Script.empty() ? std::string("made now, next to the Locomotion") : ScriptName(), pWhen, S.m_Name) });
            }
            else
            {
                const auto F = pScript->Entry(k);
                const float X = ImGui::GetFrameHeight();
                if (ImGui::Button(std::format("{} {}", S.m_Name, ScriptEventName(E)).c_str(), ImVec2(ImGui::GetContentRegionAvail().x - X - ImGui::GetStyle().ItemSpacing.x, 0))) m_ScriptNote = OpenStateScript(r, E);
                if (ImGui::IsItemHovered()) xeditor::hint::Draw({ "Open in Visual Scripting", std::format("\"{}\" in {}: the game runs it {} {} (its System {}, when {}). The preview lists the events; it does not run scripts", For, ScriptName(), pWhen, S.m_Name, F.m_System.m_Name, F.m_System.m_When) });
                ImGui::SameLine();
                if (ImGui::Button("x", ImVec2(X, 0))) m_ScriptNote = RemoveStateScript(r, E);
                if (ImGui::IsItemHovered()) xeditor::hint::Draw({ "Remove", std::format("Takes \"{}\" out of the Locomotion's script (undo in the script's editor is not aware of it)", For) });
            }
            ImGui::PopID();
            if (!m_ScriptNote.empty() && E == script_event::update) ImGui::TextWrapped("%s", m_ScriptNote.c_str());
        }
        void FunctionField() noexcept
        {
            auto* pD = Desc(); if (!pD || !m_Sel.m_bHeader || m_Sel.m_Input < 0 || m_Sel.m_Input >= int(pD->m_Inputs.size())) return;
            const int i = m_Sel.m_Input; const auto& In = pD->m_Inputs[std::size_t(i)];
            if (In.m_Function.empty())
            {
                if (ImGui::Button("New function", ImVec2(-1, 0))) m_FunctionNote = NewFunction(i);
                if (ImGui::IsItemHovered()) xeditor::hint::Draw({ "New function", std::format("A visual script that returns {} (its Default for now) and writes it into the Locomotion component every frame in the game. Edit it in Visual Scripting", In.m_Name) });
            }
            else
            {
                const auto [Name, Path] = FunctionInfo(In);
                if (Path.empty()) ImGui::TextColored(ImVec4(0.95f, 0.45f, 0.42f, 1.0f), "(a function the library no longer has)");
                else if (ImGui::Button(std::format("Open in Visual Scripting: {}", Name).c_str(), ImVec2(-1, 0))) m_FunctionNote = OpenFunction(i);
                if (ImGui::IsItemHovered()) xeditor::hint::Draw({ "Its function", "The game runs it every frame (a System on the Locomotion component); this preview shows Input Watch's value" });
            }
            if (!m_FunctionNote.empty()) ImGui::TextWrapped("%s", m_FunctionNote.c_str());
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
                if (O.m_Id == S.m_Id || O.m_Parent != S.m_Parent) continue;     // (its own table's rows: a lock is broken per level)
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

        // The SubStates property's value: what is inside and the way in
        void SubStatesField() noexcept
        {
            auto* pD = Desc(); if (!pD || m_Sel.m_Row < 0 || m_Sel.m_Row >= int(pD->m_States.size())) return;
            const auto& S = pD->m_States[std::size_t(m_Sel.m_Row)]; const auto Kids = pD->Rows(S.m_Id); const auto Id = S.m_Id;
            if (ImGui::Button(std::format("Open its table ({} states)", Kids.size()).c_str(), ImVec2(-1, 0))) { OpenLevel(Id); return; }
            if (ImGui::IsItemHovered()) xeditor::hint::Draw({ "Open", "The Conditions panel shows its states (as double-clicking its row does); the breadcrumb brings you back" });
            std::string Names; for (int i : Kids) Names += (Names.empty() ? "" : ", ") + pD->m_States[std::size_t(i)].m_Name;
            if (!Kids.empty()) ImGui::TextWrapped("Starts in %s. Inside: %s", StateName(LevelInitial(*pD, Id)).c_str(), Names.c_str());
            else ImGui::TextDisabled("Empty: open it and add its first state");
        }

        // The BlendSpace property's value: its axes (two inputs), the canvas with its clips at their points and the preview's sample (drag a
        // point to move it, drag anywhere else to move the sample: it overrides the axes' inputs in Input Watch), right-click to add / delete
        void BlendSpaceField() noexcept
        {
            auto* pD = Desc(); if (!pD || m_Sel.m_Row < 0 || m_Sel.m_Row >= int(pD->m_States.size())) return;
            const int Row = m_Sel.m_Row; const auto& S = pD->m_States[std::size_t(Row)]; bool bEdited = false;
            const auto Axis = [&](const char* pId, std::uint32_t Cur, bool bY)
            {
                if (bEdited) return;
                const int i = pD->FindInput(Cur);
                ImGui::SetNextItemWidth(std::max(60.0f, ImGui::GetContentRegionAvail().x * (bY ? 1.0f : 0.5f) - 18));
                if (!ImGui::BeginCombo(pId, i >= 0 ? pD->m_Inputs[std::size_t(i)].m_Name.c_str() : bY ? "(none: a line)" : "(pick an input)")) return;
                const auto Set = [&](std::uint32_t Id) { bEdited = true; Edit("Blend axis", [&](ld::descriptor& D) { (bY ? D.m_States[std::size_t(Row)].m_AxisY : D.m_States[std::size_t(Row)].m_AxisX) = Id; }); };
                if (bY && ImGui::Selectable("(none: a line)", !Cur)) Set(0);
                else for (auto& In : pD->m_Inputs) if (!IsBool(In.m_Type) && ImGui::Selectable(In.m_Name.c_str(), In.m_Id == Cur)) { Set(In.m_Id); break; }
                ImGui::EndCombo();
            };
            ImGui::TextDisabled("X"); ImGui::SameLine(0, 4); Axis("##ax", S.m_AxisX, false); ImGui::SameLine(0, 8); ImGui::TextDisabled("Y"); ImGui::SameLine(0, 4); Axis("##ay", S.m_AxisY, true);
            if (bEdited) return;
            const bool b2D = S.m_AxisY != 0; const int ix = pD->FindInput(S.m_AxisX), iy = pD->FindInput(S.m_AxisY);
            const auto B = BlendNow(S);
            const auto V = m_Play != play::stopped && !m_Snaps.empty() ? m_Snaps.back().m_Values : InputValues();
            const float sx = ix >= 0 && ix < int(V.size()) ? V[std::size_t(ix)] : 0.0f, sy = b2D && iy >= 0 && iy < int(V.size()) ? V[std::size_t(iy)] : 0.0f;
            // the canvas: the points' range (and the sample's), padded; Y up
            float x0 = -1, x1 = 1, y0 = -1, y1 = 1;
            if (!S.m_Points.empty()) { x0 = x1 = S.m_Points[0].m_X; y0 = y1 = S.m_Points[0].m_Y; for (auto& P : S.m_Points) { x0 = std::min(x0, P.m_X); x1 = std::max(x1, P.m_X); y0 = std::min(y0, P.m_Y); y1 = std::max(y1, P.m_Y); } }
            if (x1 - x0 < 1e-3f) { x0 -= 1; x1 += 1; } if (y1 - y0 < 1e-3f) { y0 -= 1; y1 += 1; }
            { const float px = (x1 - x0) * 0.15f, py = (y1 - y0) * 0.15f; x0 -= px; x1 += px; y0 -= py; y1 += py; }
            const float W = std::max(140.0f, ImGui::GetContentRegionAvail().x), H = b2D ? std::min(W * 0.85f, 300.0f) : 64.0f;
            const ImVec2 P0 = ImGui::GetCursorScreenPos(), P1(P0.x + W, P0.y + H);
            const auto ToS = [&](float x, float y) { return ImVec2(P0.x + (x - x0) / (x1 - x0) * W, b2D ? P1.y - (y - y0) / (y1 - y0) * H : P0.y + H * 0.5f); };
            const auto FromS = [&](ImVec2 p) { return std::pair<float, float>{ x0 + (p.x - P0.x) / W * (x1 - x0), b2D ? y0 + (P1.y - p.y) / H * (y1 - y0) : 0.0f }; };
            ImGui::InvisibleButton("##space", ImVec2(W, H), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
            const bool bHover = ImGui::IsItemHovered(), bActive = ImGui::IsItemActive();
            auto* DL = ImGui::GetWindowDrawList();
            DL->AddRectFilled(P0, P1, IM_COL32(32, 34, 38, 255), 3);
            for (float g = std::ceil(x0); g <= x1; g += 1) DL->AddLine(ToS(g, y0), b2D ? ToS(g, y1) : ImVec2(ToS(g, 0).x, P0.y), g == 0 ? IM_COL32(90, 90, 100, 255) : IM_COL32(55, 57, 62, 255));
            if (b2D) for (float g = std::ceil(y0); g <= y1; g += 1) DL->AddLine(ToS(x0, g), ToS(x1, g), g == 0 ? IM_COL32(90, 90, 100, 255) : IM_COL32(55, 57, 62, 255));
            if (ix >= 0) DL->AddText(ImVec2(P1.x - ImGui::CalcTextSize(pD->m_Inputs[std::size_t(ix)].m_Name.c_str()).x - 4, P1.y - ImGui::GetTextLineHeight() - 2), IM_COL32(150, 150, 160, 255), pD->m_Inputs[std::size_t(ix)].m_Name.c_str());
            if (b2D && iy >= 0) DL->AddText(ImVec2(P0.x + 4, P0.y + 2), IM_COL32(150, 150, 160, 255), pD->m_Inputs[std::size_t(iy)].m_Name.c_str());
            // which point is under the mouse
            const ImVec2 M = ImGui::GetMousePos(); int Hot = -1; float HotD = 81;
            for (int k = 0; k < int(S.m_Points.size()); ++k) { const auto q = ToS(S.m_Points[std::size_t(k)].m_X, S.m_Points[std::size_t(k)].m_Y); const float d = (q.x - M.x) * (q.x - M.x) + (q.y - M.y) * (q.y - M.y); if (d < HotD) { HotD = d; Hot = k; } }
            if (bHover && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            {
                if (Hot >= 0) { m_PointSel = m_PointDrag = Hot; m_DragX = S.m_Points[std::size_t(Hot)].m_X; m_DragY = S.m_Points[std::size_t(Hot)].m_Y; }
                else m_bSampleDrag = ix >= 0;
            }
            if (bActive && m_PointDrag >= 0 && m_PointDrag < int(S.m_Points.size())) { auto [x, y] = FromS(M); const float Snap = ImGui::GetIO().KeyAlt ? 0.0f : 0.05f; if (Snap > 0) { x = std::round(x / Snap) * Snap; y = std::round(y / Snap) * Snap; } m_DragX = x; m_DragY = b2D ? y : 0; }
            if (bActive && m_bSampleDrag)       // the sample drives the preview: the axes' inputs overridden (Input Watch shows it)
            {
                SyncInputs(); const auto [x, y] = FromS(M);
                if (ix >= 0) { m_Override[std::size_t(ix)] = 1; m_OverrideValue[std::size_t(ix)] = x; }
                if (b2D && iy >= 0) { m_Override[std::size_t(iy)] = 1; m_OverrideValue[std::size_t(iy)] = y; }
            }
            if (!bActive && m_PointDrag >= 0)
            {
                const int k = m_PointDrag; m_PointDrag = -1; const float x = m_DragX, y = m_DragY;
                if (k < int(S.m_Points.size()) && (x != S.m_Points[std::size_t(k)].m_X || y != S.m_Points[std::size_t(k)].m_Y)) { Edit("Move blend point", [&](ld::descriptor& D) { auto& P = D.m_States[std::size_t(Row)].m_Points[std::size_t(k)]; P.m_X = x; P.m_Y = y; }); return; }
            }
            if (!bActive) m_bSampleDrag = false;
            // the points: bigger and greener with their weight now; the selected one outlined blue
            for (int k = 0; k < int(S.m_Points.size()); ++k)
            {
                const auto& P = S.m_Points[std::size_t(k)]; const bool bDrag = k == m_PointDrag;
                const auto q = ToS(bDrag ? m_DragX : P.m_X, bDrag ? m_DragY : P.m_Y); const float w = k < int(B.m_W.size()) ? B.m_W[std::size_t(k)] : 0.0f;
                const bool bBroken = k < int(B.m_Clip.size()) && B.m_Clip[std::size_t(k)] < 0;
                DL->AddCircleFilled(q, 4 + 7 * w, bBroken ? IM_COL32(170, 60, 55, 255) : IM_COL32(int(110 - 60 * w), int(110 + 110 * w), int(120 - 50 * w), 255));
                if (k == m_PointSel) DL->AddCircle(q, 7 + 7 * w, blue_v, 0, 2);
                else if (k == Hot && bHover) DL->AddCircle(q, 7 + 7 * w, blue_faded_v, 0, 2);
                const auto Name = ClipName(P.m_Clip); const std::string L = (Name.empty() ? std::string("(no clip)") : Name) + (w > 0.005f ? std::format(" {:.0f}%", w * 100) : std::string{});
                DL->AddText(ImVec2(q.x + 8, q.y - ImGui::GetTextLineHeight() * 0.5f), w > 0.005f ? IM_COL32(230, 230, 230, 255) : IM_COL32(140, 140, 150, 255), L.c_str());
            }
            if (ix >= 0) { const auto q = ToS(std::clamp(sx, x0, x1), std::clamp(sy, y0, y1)); DL->AddCircle(q, 6, IM_COL32(255, 255, 255, 255), 0, 2); DL->AddLine(ImVec2(q.x - 9, q.y), ImVec2(q.x + 9, q.y), IM_COL32(255, 255, 255, 200)); DL->AddLine(ImVec2(q.x, q.y - 9), ImVec2(q.x, q.y + 9), IM_COL32(255, 255, 255, 200)); }
            if (bHover && !bActive) xeditor::hint::Draw({ "Blend space", Hot >= 0 ? std::format("{} at ({:g}, {:g}). Drag to move it (Alt: no snap); right-click to delete", ClipName(S.m_Points[std::size_t(Hot)].m_Clip), S.m_Points[std::size_t(Hot)].m_X, S.m_Points[std::size_t(Hot)].m_Y)
                                                                                        : std::string("Drag to move the white sample: the preview plays the blend there (its inputs are overridden in Input Watch). Right-click to add a clip here") });
            // right-click: add a clip at the mouse / delete the point
            static float s_AddX = 0, s_AddY = 0; static int s_Del = -1;
            if (bHover && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) { const auto [x, y] = FromS(M); s_AddX = std::round(x / 0.05f) * 0.05f; s_AddY = std::round(y / 0.05f) * 0.05f; s_Del = Hot; ImGui::OpenPopup("##spacectx"); }
            if (ImGui::BeginPopup("##spacectx"))
            {
                if (s_Del >= 0 && ImGui::MenuItem("Delete point")) { const int k = s_Del; Edit("Delete blend point", [&](ld::descriptor& D) { auto& Pts = D.m_States[std::size_t(Row)].m_Points; if (k < int(Pts.size())) Pts.erase(Pts.begin() + k); }); m_PointSel = -1; ImGui::EndPopup(); return; }
                bool bAdded = false;
                if (ImGui::BeginMenu(std::format("Add a clip at ({:g}, {:g})", s_AddX, b2D ? s_AddY : 0.0f).c_str()))
                {
                    for (auto& E : Clips()) if (ImGui::MenuItem(E.m_Name.c_str())) { const auto Id = E.m_Id; const float x = s_AddX, y = b2D ? s_AddY : 0.0f; bAdded = true; Edit("Add blend point", [&](ld::descriptor& D) { D.m_States[std::size_t(Row)].m_Points.push_back({ Id, x, y }); }); m_PointSel = int(Desc()->m_States[std::size_t(Row)].m_Points.size()) - 1; break; }
                    if (Clips().empty()) ImGui::TextDisabled("No package clips: set the Package in the Descriptor panel");
                    ImGui::EndMenu();
                }
                ImGui::EndPopup();
                if (bAdded) return;
            }
            // the sample in words, and the selected point's own fields
            std::string Words; for (std::size_t k = 0; k < S.m_Points.size() && k < B.m_W.size(); ++k) if (B.m_W[k] > 0.005f) Words += (Words.empty() ? "" : ", ") + ClipName(S.m_Points[k].m_Clip) + std::format(" {:.0f}%", B.m_W[k] * 100);
            ImGui::TextWrapped("At (%g%s): %s", sx, b2D ? std::format(", {:g}", sy).c_str() : "", Words.empty() ? (S.m_Points.empty() ? "no clips yet - right-click the space to add one" : "-") : Words.c_str());
            if (m_PointSel >= 0 && m_PointSel < int(S.m_Points.size()))
            {
                const int k = m_PointSel; const auto& P = S.m_Points[std::size_t(k)];
                ImGui::SetNextItemWidth(std::max(80.0f, ImGui::GetContentRegionAvail().x * 0.5f));
                if (ImGui::BeginCombo("##pclip", ClipName(P.m_Clip).empty() ? "(pick a clip)" : ClipName(P.m_Clip).c_str(), ImGuiComboFlags_HeightLarge))
                {
                    bool bPicked = false;
                    for (auto& E : Clips()) if (ImGui::Selectable(E.m_Name.c_str(), E.m_Id == P.m_Clip)) { const auto Id = E.m_Id; bPicked = true; Edit("Blend point clip", [&](ld::descriptor& D) { D.m_States[std::size_t(Row)].m_Points[std::size_t(k)].m_Clip = Id; }); break; }
                    ImGui::EndCombo();
                    if (bPicked) return;
                }
                static float XY[2] = {}; static std::pair<int, int> Key{ -1, -1 };     // (the values while dragging; the point's otherwise)
                if (Key != std::pair<int, int>{ Row, k }) { XY[0] = P.m_X; XY[1] = P.m_Y; Key = { Row, k }; }
                ImGui::SameLine(); ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
                if (b2D) ImGui::DragFloat2("##pxy", XY, 0.01f, 0, 0, "%.2f"); else ImGui::DragFloat("##pxy", XY, 0.01f, 0, 0, "%.2f");
                if (ImGui::IsItemDeactivatedAfterEdit()) { const float x = XY[0], y = b2D ? XY[1] : 0; Key = { -1, -1 }; Edit("Move blend point", [&](ld::descriptor& D) { auto& Q = D.m_States[std::size_t(Row)].m_Points[std::size_t(k)]; Q.m_X = x; Q.m_Y = y; }); return; }
                if (!ImGui::IsItemActive()) { XY[0] = P.m_X; XY[1] = P.m_Y; }
            }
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
            if (m_Play == play::stopped) ImGui::TextDisabled("Stopped: showing %s", Desc() && m_Sel.m_Row >= 0 && m_Sel.m_Row < int(Desc()->m_States.size()) ? StateName(LeafOf(Desc()->m_States[m_Sel.m_Row].m_Id)).c_str() : "-");
            else ImGui::TextDisabled("%s %.2f s%s", PathText(PathIds()).c_str(), LeafRT().m_TimeInState, m_RT.ExitOpen(0) ? "" : " (exit closed)");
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
                if (m_Play == play::stopped) { if (pD && m_Sel.m_Row >= 0 && m_Sel.m_Row < int(pD->m_States.size())) Shows = LeafOf(pD->m_States[m_Sel.m_Row].m_Id); T = double(m_ATr.m_Time) / tl::animation_ticks_per_second_v; }      // stopped: still, at the Timeline's playhead (a sub-state: its start path's leaf)
                else
                {
                    Shows = m_RT.Leaf(); T = LeafRT().m_TimeInState + m_ClipOffset;
                    if (const int t = ShownTick(); m_iInspect >= 0 && t >= 0 && !m_Paths[std::size_t(t)].empty())
                    { Shows = m_Paths[std::size_t(t)].back(); T = 0; for (int k = t; k >= 0 && !m_Paths[std::size_t(k)].empty() && m_Paths[std::size_t(k)].back() == Shows; --k) T += tick_dt_v; }
                }
                auto* pP = Package(); const int si = pD ? pD->FindState(Shows) : -1;
                const bool bBlend = si >= 0 && pD->m_States[std::size_t(si)].m_Pose == ld::pose_kind::blend_space;
                const auto BN = bBlend ? BlendNow(pD->m_States[std::size_t(si)]) : blend_now{};
                const int c = bBlend ? BN.m_Main : ClipOf(Shows);
                if (pP && c >= 0 && pP->m_nBones == pSkeleton->getBones().size())
                {
                    auto& Clip = pP->getClips()[c]; const double Len = bBlend ? double(BN.m_Length) : Clip.m_FPS > 0 ? double(Clip.m_nFrames) / Clip.m_FPS : 0;
                    const bool bLoop = si < 0 || pD->m_States[si].m_bLoop || m_Play == play::stopped || bBlend;
                    // (a blend space running: its shared phase; else the state's time on its clip / the blend's cycle)
                    const float Time = bBlend && m_Play != play::stopped && m_iInspect < 0 ? float((m_Phase - std::floor(m_Phase)) * Len) : float(Len > 0 ? (bLoop ? std::fmod(T, Len) : std::min(T, Len)) : 0);
                    // the state's local pose: a clip at Time; a blend space: every clip with a weight at the same phase, mixed (a running weighted mean)
                    const auto SampleAt = [&](float t, xanimation::pose& Out)
                    {
                        if (!bBlend || Len <= 0) { SampleLocal(*pP, c, t, Out); return; }
                        float wAcc = 0; thread_local xanimation::pose Pk, Mix;
                        for (std::size_t k = 0; k < BN.m_Clip.size(); ++k)
                        {
                            if (BN.m_Clip[k] < 0 || BN.m_W[k] < 1e-3f) continue;
                            SampleLocal(*pP, BN.m_Clip[k], float(std::fmod(double(t) / Len, 1.0) * BN.m_Len[k]), Pk);
                            wAcc += BN.m_W[k]; if (wAcc == BN.m_W[k]) Out = Pk; else { xanimation::Blend(Out, Pk, BN.m_W[k] / wAcc, Mix); Out = Mix; }
                        }
                    };
                    // a switch while running carries the previous motion on and fades it (inertialization)
                    const bool bRunning = m_Play != play::stopped && m_iInspect < 0;
                    const float Dt = float(double(m_Ticks - m_ShownTicks) * tick_dt_v);
                    SampleAt(Time, m_NewPose);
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
                        else if (Blend > 0 && m_nShown >= 2) { SampleAt(std::max(0.0f, Time - Dt), m_NewPrev); SampleAt(std::max(0.0f, Time - 2 * Dt), m_NewPrev2); m_Inert.Start(m_Shown[0], m_Shown[1], m_NewPrev, m_NewPrev2, Dt, Blend * 0.25f); }     // the new source at the shown poses' instants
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
                const int i = ShownTick();
                ImGui::TextWrapped("%s tick %llu: %s -> %s (%s), path %s%s%s%s", m_iInspect < 0 ? "Latest" : "Inspecting", (unsigned long long)pT->m_Tick, StateName(pT->m_Before).c_str(), StateName(pT->m_After).c_str(), st::ReasonName(pT->m_Reason), PathText(ShownPath()).c_str(),
                                   pT->m_Latched ? std::format(", latched: {}", StateName(pT->m_Latched)).c_str() : "", i >= 0 && i < int(m_Fired.size()) && !m_Fired[i].empty() ? ". Events: " : "", i >= 0 && i < int(m_Fired.size()) ? m_Fired[i].c_str() : "");
                if (m_iInspect >= 0) { ImGui::SameLine(); if (ImGui::SmallButton("Back to live")) m_iInspect = -1; }
            }
        }
    };

    namespace cmd_detail
    {
        inline int StateRow(const ld::descriptor& D, const std::string& N) noexcept { for (int k = 0; k < int(D.m_States.size()); ++k) if (D.m_States[std::size_t(k)].m_Name == N) return k; return -1; }
        inline int InputRow(const ld::descriptor& D, const std::string& N) noexcept { for (int k = 0; k < int(D.m_Inputs.size()); ++k) if (D.m_Inputs[std::size_t(k)].m_Name == N) return k; return -1; }
        // Split on a separator, trimmed, empty pieces dropped
        inline std::vector<std::string> Split(const std::string& S, char Sep)
        {
            std::vector<std::string> V; std::size_t a = 0;
            while (a <= S.size())
            {
                std::size_t b = S.find(Sep, a); if (b == std::string::npos) b = S.size();
                auto P = S.substr(a, b - a); P.erase(0, P.find_first_not_of(" \t")); P.erase(P.find_last_not_of(" \t") + 1);
                if (!P.empty()) V.push_back(P);
                a = b + 1;
            }
            return V;
        }
    }

    inline std::string run_cmd::Query() noexcept
    {
        using namespace cmd_detail;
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
            const auto& L = m_S.LeafRT();
            std::string Ev;     // the state events these ticks fired (the game's Locomotion component publishes the same; scripts run on them)
            for (std::size_t t = m_S.m_Paths.size() >= std::size_t(n) ? m_S.m_Paths.size() - std::size_t(n) : 0; t < m_S.m_Paths.size(); ++t)
            {
                const auto E = xlocomotion::StateEvents(t ? m_S.PathText(m_S.m_Paths[t - 1]) : std::string{}, m_S.PathText(m_S.m_Paths[t]));
                for (std::size_t a = 0; a < E.size();) { auto b = E.find('\n', a); Ev += (Ev.empty() ? "; events: " : ", ") + E.substr(a, b - a); a = b + 1; }
            }
            return std::format("tick {}: {} ({:.2f} s, exit {}{}{}{}{})", m_S.m_Trace.size(), m_S.PathText(m_S.PathIds()), L.m_TimeInState, m_S.m_RT.ExitOpen(0) ? "open" : "closed", m_S.BlendWords(m_S.m_RT.Leaf()), L.m_BlendLeft > 0 ? std::format(", switch blend {:.2f} s left", L.m_BlendLeft) : std::string{}, m_S.m_Inert.m_bActive ? std::format(", blending {:.2f} s", m_S.m_Inert.m_Elapsed) : m_S.m_XFade.m_bActive ? std::format(", crossfading {:.2f} of {:.2f} s", m_S.m_XFade.m_Elapsed, m_S.m_XFade.m_Time) : std::string{}, m_S.m_bInStep ? std::format(", clip from {:.2f} s (in step, landing {:.0f} deg off{})", m_S.m_ClipOffset, std::acos(std::clamp(m_S.m_InStepAlike, -1.0f, 1.0f)) * 57.2958f, m_S.m_InStepError >= 0 ? std::format(", {:.1f} cm", m_S.m_InStepError * 100) : std::string{}) : m_S.m_MatchError >= 0 ? std::format(", clip from {:.2f} s ({}pose matched, {:.1f} cm off)", m_S.m_ClipOffset, m_S.m_InStepError >= 0 ? std::format("in step {:.1f} cm off: ", m_S.m_InStepError * 100) : std::string{}, m_S.m_MatchError * 100) : std::string{}) + Ev;
        }
        case kind::trace:
        {   // the top table's decision (as before), its path, and every level's decision (each against its own table)
            if (m_S.m_Trace.empty() || m_S.m_Trace.back().empty()) return "{}";
            const auto& T = m_S.m_Trace.back();
            std::string J = st::DecisionTraceJson(m_S.m_Table, T.front()); J.pop_back();
            J += ",\"path\":\"" + m_S.PathText(m_S.m_Paths.back()) + "\",\"levels\":[";
            for (std::size_t k = 0; k < T.size(); ++k) { const auto* pT = m_S.TableOf(m_S.m_Table, T[k].m_Before); J += (k ? "," : "") + st::DecisionTraceJson(pT ? *pT : m_S.m_Table, T[k]); }
            return J + "]}";
        }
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
        case kind::restart: m_S.Start(session::play::paused); return "restarted: " + m_S.PathText(m_S.PathIds());
        case kind::select:
        {
            std::string C; GetArg(m_Parser, m_hA, A); GetArg(m_Parser, m_hB, B); GetArg(m_Parser, m_hC, C);
            const int r = StateRow(*pD, A), i = InputRow(*pD, B);
            if (!A.empty() && r < 0) return "LocoSelect: no state named " + A;
            if (!B.empty() && i < 0) return "LocoSelect: no input named " + B;
            if (r < 0) { if (i < 0) return "LocoSelect: name a state or an input"; m_S.m_Sel.m_Input = i; m_S.m_Sel.m_bHeader = true; m_S.m_Sel.m_bExit = false; return "selected input " + B; }
            m_S.OpenLevel(pD->m_States[std::size_t(r)].m_Parent);       // its table is the one shown
            m_S.m_Sel = { r, i, C == "1" && i < 0, false };
            return "selected " + A + (i >= 0 ? ", its condition on " + B : C == "1" ? ", its exit" : "");
        }
        case kind::open:
        {
            GetArg(m_Parser, m_hA, A);
            std::uint32_t L = 0;
            if (A == "..") { const int p = pD->FindState(m_S.m_Level); L = p < 0 ? 0 : pD->m_States[std::size_t(p)].m_Parent; }
            else if (!A.empty())
            {
                const int r = StateRow(*pD, A); if (r < 0) return "LocoOpen: no state named " + A;
                if (pD->m_States[std::size_t(r)].m_Pose != ld::pose_kind::sub_states) return "LocoOpen: " + A + " has no sub-states (its Pose)";
                L = pD->m_States[std::size_t(r)].m_Id;
            }
            m_S.OpenLevel(L);
            std::string Out = "Top"; for (auto Id : m_S.LevelChain()) Out += " > " + m_S.StateName(Id);
            Out += ": "; bool bFirst = true;
            for (int i : m_S.LevelRows()) { Out += (bFirst ? "" : ", ") + pD->m_States[std::size_t(i)].m_Name; bFirst = false; }
            return Out;
        }
        case kind::add:
        {
            std::string Pose, When, Clip, BreakBy; GetArg(m_Parser, m_hA, A); GetArg(m_Parser, m_hB, B); GetArg(m_Parser, m_hC, Pose); GetArg(m_Parser, m_hD, When); GetArg(m_Parser, m_hE, Clip); GetArg(m_Parser, m_hF, BreakBy);
            if (A.empty() || StateRow(*pD, A) >= 0) return "LocoAdd: a state needs a new name (" + A + ")";
            std::uint32_t Parent = m_S.m_Level;
            if (!B.empty()) { const int p = StateRow(*pD, B); if (p < 0 || pD->m_States[std::size_t(p)].m_Pose != ld::pose_kind::sub_states) return "LocoAdd: " + B + " is not a state with sub-states"; Parent = pD->m_States[std::size_t(p)].m_Id; }
            ld::state S; S.m_Name = A; S.m_Parent = Parent;
            S.m_Pose = Pose == "blend" ? ld::pose_kind::blend_space : Pose == "sub" ? ld::pose_kind::sub_states : ld::pose_kind::clip;
            if (!Clip.empty()) { for (auto& E : m_S.Clips()) if (E.m_Name == Clip) S.m_Clip = E.m_Id; if (!S.m_Clip) return "LocoAdd: the package has no clip named " + Clip; }
            for (auto& N : Split(BreakBy, ',')) { const int b = StateRow(*pD, N); if (b < 0) return "LocoAdd: no state named " + N; S.m_BreakLock.push_back(pD->m_States[std::size_t(b)].m_Id); }
            for (auto& W : Split(When, ';'))
            {   // "<input name> <op> [a [b]]": the op is the first word that is one
                static constexpr std::pair<const char*, st::op> Ops[] = { {"==", st::op::eq}, {"!=", st::op::ne}, {">=", st::op::ge}, {"<=", st::op::le}, {">", st::op::gt}, {"<", st::op::lt}, {"between", st::op::between}, {"became_true", st::op::became_true}, {"became_false", st::op::became_false} };
                const auto Words = Split(W, ' '); std::size_t o = 0; st::op Op = st::op::any;
                for (; o < Words.size() && Op == st::op::any; ++o) for (auto& [N, V] : Ops) if (Words[o] == N) Op = V;
                if (Op == st::op::any) return "LocoAdd: no operator in '" + W + "'";
                std::string In; for (std::size_t k = 0; k + 1 < o; ++k) In += (k ? " " : "") + Words[k];
                const int i = InputRow(*pD, In); if (i < 0) return "LocoAdd: no input named " + In;
                ld::condition C; C.m_Input = pD->m_Inputs[std::size_t(i)].m_Id; C.m_Op = Op;
                if (o < Words.size()) C.m_A = float(std::atof(Words[o].c_str())); if (o + 1 < Words.size()) C.m_B = float(std::atof(Words[o + 1].c_str()));
                S.m_Conditions.push_back(C);
            }
            m_S.Edit("Add state", [&](ld::descriptor& D)
            {
                S.m_Id = D.m_NextId++;
                const int p = Parent ? D.FindState(Parent) : -1; auto& Cols = p >= 0 ? D.m_States[std::size_t(p)].m_SubColumns : D.m_Columns;
                for (auto& C : S.m_Conditions) if (std::find(Cols.begin(), Cols.end(), C.m_Input) == Cols.end()) Cols.push_back(C.m_Input);    // (a condition's input shows as a column: no hidden rules)
                const auto R = D.Rows(Parent); const int At = R.empty() ? (p >= 0 ? p + 1 : int(D.m_States.size())) : R.back() + 1;
                D.m_States.insert(D.m_States.begin() + At, S);
            });
            m_S.ApplyEdits();
            return "added " + A + " in " + (Parent ? m_S.StateName(Parent) : std::string("the top table"));
        }
        case kind::dup:
        {
            GetArg(m_Parser, m_hA, A); const int r = StateRow(*pD, A); if (r < 0) return "LocoDuplicate: no state named " + A;
            const auto Copy = pD->m_States[std::size_t(r)]; const std::size_t n0 = pD->m_States.size();
            m_S.AddState(r + 1, &Copy); m_S.ApplyEdits();
            return std::format("added {} ({} states copied)", m_S.Desc()->m_States[std::size_t(r + 1)].m_Name, m_S.Desc()->m_States.size() - n0);
        }
        case kind::del:
        {
            GetArg(m_Parser, m_hA, A); const int r = StateRow(*pD, A); if (r < 0) return "LocoDelete: no state named " + A;
            m_S.DeleteState(r); m_S.ApplyEdits();
            return "deleted " + A;
        }
        case kind::blend:
        {
            std::string C, Add, Clear; GetArg(m_Parser, m_hA, A); GetArg(m_Parser, m_hB, B); GetArg(m_Parser, m_hC, C); GetArg(m_Parser, m_hD, Add); GetArg(m_Parser, m_hE, Clear);
            const int r = StateRow(*pD, A); if (r < 0) return "LocoBlend: no state named " + A;
            if (pD->m_States[std::size_t(r)].m_Pose != ld::pose_kind::blend_space) return "LocoBlend: " + A + "'s Pose is not a blend space";
            const int x = B.empty() ? -2 : InputRow(*pD, B), y = C.empty() ? -2 : C == "none" ? -3 : InputRow(*pD, C);
            if (x == -1) return "LocoBlend: no input named " + B; if (y == -1) return "LocoBlend: no input named " + C;
            ld::blend_point P{};
            if (!Add.empty())
            {
                const auto W = Split(Add, ' '); if (W.size() < 2) return "LocoBlend: -Add \"Clip x [y]\"";
                for (auto& E : m_S.Clips()) if (E.m_Name == W[0]) P.m_Clip = E.m_Id; if (!P.m_Clip) return "LocoBlend: the package has no clip named " + W[0];
                P.m_X = float(std::atof(W[1].c_str())); P.m_Y = W.size() > 2 ? float(std::atof(W[2].c_str())) : 0.0f;
            }
            if (x != -2 || y != -2 || !Add.empty() || Clear == "1")
                m_S.Edit("Edit blend space", [&](ld::descriptor& D)
                {
                    auto& S = D.m_States[std::size_t(r)];
                    if (x >= 0) S.m_AxisX = D.m_Inputs[std::size_t(x)].m_Id;
                    if (y >= 0) S.m_AxisY = D.m_Inputs[std::size_t(y)].m_Id; else if (y == -3) S.m_AxisY = 0;
                    if (Clear == "1") S.m_Points.clear();
                    if (P.m_Clip) S.m_Points.push_back(P);
                });
            m_S.ApplyEdits();
            const auto& S = m_S.Desc()->m_States[std::size_t(r)]; const auto BN = m_S.BlendNow(S);
            std::string Out = std::format("{}: X {}, Y {};", A, S.m_AxisX ? m_S.InputName(S.m_AxisX) : "-", S.m_AxisY ? m_S.InputName(S.m_AxisY) : "-");
            for (std::size_t k = 0; k < S.m_Points.size(); ++k) Out += std::format(" {} ({:g}, {:g}) w {:.2f};", m_S.ClipName(S.m_Points[k].m_Clip), S.m_Points[k].m_X, S.m_Points[k].m_Y, k < BN.m_W.size() ? BN.m_W[k] : 0.0f);
            return Out + std::format(" cycle {:.2f} s", BN.m_Length);
        }
        case kind::function:
        {
            GetArg(m_Parser, m_hA, A); GetArg(m_Parser, m_hB, B); const int i = InputRow(*pD, A); if (i < 0) return "LocoFunction: no input named " + A;
            if (B == "new") { if (auto E = m_S.NewFunction(i); !E.empty()) return "LocoFunction: " + E; }
            else if (B == "open") { if (auto E = m_S.OpenFunction(i); !E.empty()) return "LocoFunction: " + E; }
            const auto& In = m_S.Desc()->m_Inputs[std::size_t(i)];
            if (In.m_Function.empty()) return A + ": no function (its Default)";
            const auto [Name, Path] = m_S.FunctionInfo(In);
            return std::format("{}: function {:016X} {}{}", A, In.m_Function.m_Instance.m_Value, Name, B == "open" ? " (opened)" : "");
        }
        case kind::script:
        {
            GetArg(m_Parser, m_hA, A); GetArg(m_Parser, m_hB, B); std::string Do; GetArg(m_Parser, m_hC, Do);
            const int r = StateRow(*pD, A); if (r < 0) return "LocoScript: no state named " + A;
            const auto E = B == "Enter" ? session::script_event::enter : B == "Exit" ? session::script_event::exit : B == "Update" ? session::script_event::update : session::script_event(-1);
            if (int(E) < 0) return "LocoScript: -Event is Enter, Exit or Update";
            std::string W; GetArg(m_Parser, m_hD, W); const int wi = W.empty() ? -1 : InputRow(*pD, W);
            if (!W.empty() && wi < 0) return "LocoScript: no input named " + W;
            if (Do == "new" || Do == "add") { if (auto Er = m_S.AddStateScript(r, E, wi); !Er.empty()) return "LocoScript: " + Er; }
            else if (Do == "remove") { if (auto Er = m_S.RemoveStateScript(r, E); !Er.empty()) return "LocoScript: " + Er; return std::format("{} {}: removed from {}", A, session::ScriptEventName(E), m_S.ScriptName()); }
            else if (Do == "open") { if (auto Er = m_S.OpenStateScript(r, E); !Er.empty()) return "LocoScript: " + Er; }
            const auto For = m_S.ScriptFor(m_S.Desc()->m_States[std::size_t(r)].m_Id, E);
            const auto* pS = m_S.Script(); const auto k = pS ? pS->FindFor(For) : std::string::npos;
            if (k == std::string::npos) return std::format("{} {}: no script function ({}: {})", A, session::ScriptEventName(E), pS ? "the Locomotion's script" : "no script yet", pS ? m_S.ScriptName() : std::string("Add makes it"));
            const auto F = pS->Entry(k);
            return std::format("{} {}: {} - function {} in {}, runs when {}{}", A, session::ScriptEventName(E), For, F.m_Name, m_S.ScriptName(), F.m_System.m_When, Do == "open" ? " (opened)" : "");
        }
        case kind::events:
        {
            GetArg(m_Parser, m_hA, A); const int r = StateRow(*pD, A); if (r < 0) return "LocoEvents: no state named " + A;
            const auto Clip = pD->m_States[std::size_t(r)].m_Clip;
            if (auto E = m_S.OpenClipEvents(Clip); !E.empty()) return "LocoEvents: " + E;
            return std::format("{}: the package's editor is open at {}", A, m_S.ClipName(Clip));
        }
        case kind::newinput:
        {
            GetArg(m_Parser, m_hA, A); GetArg(m_Parser, m_hB, B);
            if (A.empty() || InputRow(*pD, A) >= 0) return "LocoNewInput: an input needs a new name (" + A + ")";
            m_S.Edit("Add input", [&](ld::descriptor& D)
            {
                ld::input I; I.m_Id = D.m_NextId++; I.m_Name = A;
                I.m_Type = B == "Bool" ? st::value_type::boolean : B == "Int" ? st::value_type::integer : st::value_type::number;
                D.m_Inputs.push_back(I);
            });
            m_S.ApplyEdits(); m_S.SyncInputs();
            return "added input " + A;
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
            if (!bOk) return "only the exit (at its end) and the blends are dragged here; the events are the package's (the Events row's Edit button opens it)";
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
    // the Events row: an Edit button opens the package's editor at this clip (the events are edited there)
    inline float author_rows::HeaderWidth(const tl::row_desc& R) { return R.m_Id == arow_events ? 44.0f : 0.0f; }
    inline void  author_rows::Header(const tl::row_desc& R, tl::document&, const ImRect& Box)
    {
        auto* pD = m_S.Desc(); if (R.m_Id != arow_events || !pD || m_S.m_Sel.m_Row < 0 || m_S.m_Sel.m_Row >= int(pD->m_States.size())) return;
        const auto Clip = pD->m_States[m_S.m_Sel.m_Row].m_Clip;
        ImGui::SetCursorScreenPos(Box.Min);
        ImGui::BeginDisabled(!Clip);
        if (ImGui::Button("Edit##events", Box.GetSize())) { const auto E = m_S.OpenClipEvents(Clip); m_S.m_ATL.m_Reply = E.empty() ? "the package's editor is open at " + m_S.ClipName(Clip) : E; }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            xeditor::hint::Draw({ "Edit the events", Clip ? std::format("Opens the animation package's editor at {}: its events are edited there, and this row follows", m_S.ClipName(Clip)) : std::string("The state plays no clip") });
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
            for (int i = 0; i < int(pD->m_States.size()); ++i) { tl::row_desc R; R.m_Id = std::uint64_t(i) + 1; R.m_Type = 1; R.m_Name = std::string(std::size_t(2 * std::max(0, pD->Depth(pD->m_States[i].m_Id))), ' ') + pD->m_States[i].m_Name; R.m_bToggles = false; R.m_Color = IM_COL32(86, 132, 210, 255); Out.push_back(R); }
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
        const auto On = [&](int k) { const auto& P = m_S.m_Paths[std::size_t(k)]; return std::find(P.begin(), P.end(), Id) != P.end(); };
        for (int k = 0; k < int(m_S.m_Paths.size()); )     // a bar while on the active path; a mark where it was waiting
        {
            if (On(k))
            {
                int e = k; while (e + 1 < int(m_S.m_Paths.size()) && On(e + 1)) ++e;
                tl::item I; I.m_Ref = { R.m_Id, ++n }; I.m_Kind = tl::item_kind::interval; I.m_Seg = { tl::tick(k) * tl_per_tick_v, tl::tick(e + 1) * tl_per_tick_v }; I.m_Label = pD->m_States[iState].m_Name; Out.push_back(I);
                k = e + 1; continue;
            }
            bool bBlocked = false;
            if (k < int(m_S.m_Trace.size())) for (auto& D : m_S.m_Trace[std::size_t(k)]) for (auto& RT : D.m_Rows) bBlocked |= RT.m_State == Id && RT.m_Status == st::row_status::blocked;
            if (bBlocked) { tl::item I; I.m_Ref = { R.m_Id, ++n }; I.m_Kind = tl::item_kind::key; I.m_Seg = { tl::tick(k) * tl_per_tick_v, tl::tick(k) * tl_per_tick_v }; I.m_Color = IM_COL32(230, 170, 60, 255); Out.push_back(I); }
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
