#ifndef XLOCOMOTION_DESCRIPTOR_H
#define XLOCOMOTION_DESCRIPTOR_H
#pragma once

// What the user edits and saves for a Locomotion (the resource type keeps its id and file name, "LocomotionController"): the SUBJECT it
// moves (anything with a rig or a body: a walker, a car, a door), its INPUTS (each a visual-script function returning a value), its STATES
// (the decision table, top row wins: each state's CONDITIONS test inputs to true / false; its exit, its pose source) and, optional, a trained physics controller (Ragdoll + Bundle: the compiler checks the bundle
// against that body and packs it). The state table is xanimation::state's; ToTable() turns this into it. Ids are stable; names are for people.
#include "dependencies/xresource_pipeline_v2/source/xresource_pipeline.h"
#include "dependencies/xAnimation/source/state/xanimation_state_table.h"
#include "dependencies/xAnimation/source/blend/xanimation_blend_space.h"
#include "plugins/xragdoll.plugin/source/xragdoll_ref.h"
#include "xlocomotion_ref.h"
#include <array>
#include <string>
#include <vector>

namespace xlocomotion_desc
{
    inline static constexpr auto    resource_type_guid_v    = xrsc::locomotion_controller_type_guid_v;
    using skeleton_ref      = xresource::def_guid<xresource::type_guid(xresource::guid_generator::Instance64FromString("xSkeleton"))>;
    using geom_skin_ref     = xresource::def_guid<xresource::type_guid(xresource::guid_generator::Instance64FromString("GeomSkin"))>;
    using anim_package_ref  = xresource::def_guid<xresource::type_guid(xresource::guid_generator::Instance64FromString("xAnimPackage"))>;
    using visual_script_ref = xresource::def_guid<xresource::type_guid(xresource::guid_generator::Instance64FromString("VisualScript"))>;

    namespace st = xanimation::state;
    static constexpr auto value_type_v = std::array
    { xproperty::settings::enum_item("Bool",    st::value_type::boolean)
    , xproperty::settings::enum_item("Int",     st::value_type::integer)
    , xproperty::settings::enum_item("Float",   st::value_type::number)
    , xproperty::settings::enum_item("Trigger", st::value_type::trigger)
    , xproperty::settings::enum_item("Enum",    st::value_type::enumeration)
    };
    static constexpr auto op_v = std::array
    { xproperty::settings::enum_item("Any",          st::op::any)
    , xproperty::settings::enum_item("==",           st::op::eq)
    , xproperty::settings::enum_item("!=",           st::op::ne)
    , xproperty::settings::enum_item(">",            st::op::gt)
    , xproperty::settings::enum_item(">=",           st::op::ge)
    , xproperty::settings::enum_item("<",            st::op::lt)
    , xproperty::settings::enum_item("<=",           st::op::le)
    , xproperty::settings::enum_item("Between",      st::op::between)
    , xproperty::settings::enum_item("Became true",  st::op::became_true)
    , xproperty::settings::enum_item("Became false", st::op::became_false)
    , xproperty::settings::enum_item("Any of",       st::op::in_set)
    };
    static constexpr auto exit_v = std::array
    { xproperty::settings::enum_item("Immediately",      st::exit_kind::immediate)
    , xproperty::settings::enum_item("At its end",       st::exit_kind::at_end)
    , xproperty::settings::enum_item("On a named marker", st::exit_kind::named)
    };
    static constexpr auto while_closed_v = std::array
    { xproperty::settings::enum_item("Expire", st::while_closed::expire)
    , xproperty::settings::enum_item("Latch",  st::while_closed::latch)
    };

    // How the switch INTO a state blends (R238): inertialization carries the previous motion on and fades it (works out of any pose);
    // a crossfade mixes the previous clip, still playing, into the new one (very different poses: lying -> standing)
    enum class blend_how : std::uint8_t { inertialize, crossfade };
    static constexpr auto blend_how_v = std::array
    { xproperty::settings::enum_item("Inertialize", blend_how::inertialize)
    , xproperty::settings::enum_item("Crossfade",   blend_how::crossfade)
    };
    // When the switch into a state comes while the previous switch still blends (an interruption; Playables Animator's IgnoreCrossfade /
    // WaitCrossfade): blend from what is shown, cut (no blend), or wait for the running blend to end
    enum class on_interrupt : std::uint8_t { blend, cut, wait };
    static constexpr auto on_interrupt_v = std::array
    { xproperty::settings::enum_item("Blend", on_interrupt::blend)
    , xproperty::settings::enum_item("Cut",   on_interrupt::cut)
    , xproperty::settings::enum_item("Wait",  on_interrupt::wait)
    };

    // A Blend In exception: coming from this state, the blend takes this long (a landing from a fall settles faster)
    struct blend_from
    {
        std::uint32_t   m_From = 0;             // a state's id
        float           m_Time = 0.1f;
        XPROPERTY_DEF
        ( "BlendFrom", blend_from
        , obj_member<"From", &blend_from::m_From, member_help<"Coming from this state">>
        , obj_member<"Time", &blend_from::m_Time, member_help<"Seconds the blend takes instead of the state's Blend In">>
        )
    };
    XPROPERTY_REG(blend_from)

    // An input: a value the subject's script returns each tick (a speed, an intent, a grounded flag, a door's angle)
    struct input
    {
        std::uint32_t       m_Id = 0;
        std::string         m_Name;
        st::value_type      m_Type = st::value_type::number;
        float               m_Default = 0;      // its value before the script runs (and in the editor's preview)
        std::string         m_Unit;             // shown next to the value (m/s, deg); empty for a bool
        visual_script_ref   m_Function = {};    // the function that returns it
        std::vector<std::string> m_Names;       // an Enum: its values' names (the value is the index)
        XPROPERTY_DEF
        ( "Input", input
        , obj_member<"Id",       &input::m_Id, member_flags<flags::DONT_SHOW>>
        , obj_member<"Name",     &input::m_Name>
        , obj_member<"Type",     &input::m_Type, member_enum_span<value_type_v>>
        , obj_member<"Default",  &input::m_Default>
        , obj_member<"Unit",     &input::m_Unit>
        , obj_member<"Function", &input::m_Function>
        , obj_member<"Names",    &input::m_Names, member_help<"An Enum's values, in order (the script returns the index)">
                    , member_dynamic_flags<+[](const input& O) { xproperty::flags::type F{}; F.m_bDontShow = O.m_Type != st::value_type::enumeration; return F; }> >
        )
    };
    XPROPERTY_REG(input)


    // A condition: one input tested to true / false (a cell of the table)
    struct condition
    {
        std::uint32_t   m_Input = 0;            // the input's id
        st::op          m_Op = st::op::any;
        float           m_A = 0, m_B = 0;
        XPROPERTY_DEF
        ( "Condition", condition
        , obj_member<"Input", &condition::m_Input>
        , obj_member<"Op",    &condition::m_Op, member_enum_span<op_v>>
        , obj_member<"A",     &condition::m_A>
        , obj_member<"B",     &condition::m_B, member_help<"Between: the upper end">>
        )
    };
    XPROPERTY_REG(condition)

    // A rhythm channel of the subject (R238): an effector whose touch-downs pace it (a foot, a paw); baked over every clip from its
    // contacts (xanimation::rhythm), so transitions can start in step. More kinds (a wheel's turn, a script's phase) come later.
    struct rhythm_channel
    {
        std::uint32_t   m_Id = 0;
        std::string     m_Name;
        std::string     m_Bone;                 // the effector (its touch-downs: low and still)
        XPROPERTY_DEF
        ( "Rhythm", rhythm_channel
        , obj_member<"Id",   &rhythm_channel::m_Id, member_flags<flags::DONT_SHOW>>
        , obj_member<"Name", &rhythm_channel::m_Name>
        , obj_member<"Bone", &rhythm_channel::m_Bone, member_help<"The effector whose touch-downs pace this channel (a foot, a paw, a hoof)">>
        )
    };
    XPROPERTY_REG(rhythm_channel)

    // What a state plays (R232, its POSE SOURCE): one clip; a blend space (clips at points of one or two inputs, blended by where the
    // inputs are, every frame, no memory); or sub-states (its own table of states, the same kind as this one, nested)
    enum class pose_kind : std::uint8_t { clip, blend_space, sub_states };
    static constexpr auto pose_kind_v = std::array
    { xproperty::settings::enum_item("Clip",        pose_kind::clip)
    , xproperty::settings::enum_item("Blend space", pose_kind::blend_space)
    , xproperty::settings::enum_item("Sub-states",  pose_kind::sub_states)
    };
    // A clip of a blend space, at its point (the values of the space's inputs where it plays alone)
    struct blend_point
    {
        std::uint64_t   m_Clip = 0;             // a clip of the package, by its stable id
        float           m_X = 0, m_Y = 0;
        XPROPERTY_DEF
        ( "BlendPoint", blend_point
        , obj_member<"Clip", &blend_point::m_Clip>
        , obj_member<"X",    &blend_point::m_X>
        , obj_member<"Y",    &blend_point::m_Y>
        )
    };
    XPROPERTY_REG(blend_point)

    inline constexpr std::uint32_t start_pose_match_v = 0xFFFFFFFFu;     // StartInStep: the clip starts at its frame nearest the pose the character has (R236, step 7)

    struct state
    {
        std::uint32_t               m_Id = 0;
        std::string                 m_Name;
        std::vector<condition>      m_Conditions;           // all must hold
        st::exit_kind               m_Exit = st::exit_kind::immediate;
        std::string                 m_ExitMarker;           // named: the clip event that opens the exit
        std::uint32_t               m_ExitRhythm = 0;       // named: or a rhythm channel's id - its next touch-down opens the exit (switch only at a planted foot, R238)
        float                       m_Length = 0;           // at its end: seconds
        st::while_closed            m_WhileClosed = st::while_closed::expire;
        std::vector<std::uint32_t>  m_BreakLock;            // state ids that may interrupt while the exit is closed
        std::uint64_t               m_Clip = 0;             // the pose source: a clip of the package, by its stable id (xanim_package_desc::ClipId); blend trees, matching sets later
        bool                        m_bLoop = true;
        float                       m_BlendIn = 0.2f;       // seconds the switch into this state takes to settle (inertialization, R238)
        std::uint32_t               m_StartInStep = 0;      // a rhythm channel's id: the clip starts at the phase the previous clip had on it; 0 = at its start; start_pose_match_v: pose matched
        blend_how                   m_BlendHow = blend_how::inertialize;
        std::vector<blend_from>     m_BlendFrom;            // exceptions to BlendIn per state it comes from
        on_interrupt                m_WhenInterrupting = on_interrupt::blend;
        std::uint32_t               m_Parent = 0;           // the sub-state whose table this row is in (0: the top table)
        pose_kind                   m_Pose = pose_kind::clip;
        std::uint32_t               m_AxisX = 0, m_AxisY = 0;   // a blend space's inputs (ids); no Y: a line (1D)
        std::vector<blend_point>    m_Points;
        float                       m_AxisSmoothing = 0.15f;    // a blend space: seconds its sample takes to follow the inputs (95 %); 0: at once
        std::uint32_t               m_SubInitial = 0, m_SubFallback = 0;    // sub-states: the child table's start and fallback states (0: its top row / none)
        std::vector<std::uint32_t>  m_SubColumns;           // sub-states: the inputs its table shows as columns (the same inputs; its own subset)
        float BlendTime(std::uint32_t From) const noexcept { for (auto& E : m_BlendFrom) if (E.m_From == From) return E.m_Time; return m_BlendIn; }
        XPROPERTY_DEF
        ( "State", state
        , obj_member<"Id",          &state::m_Id, member_flags<flags::DONT_SHOW>>
        , obj_member<"Parent",      &state::m_Parent, member_flags<flags::DONT_SHOW>>
        , obj_member<"Pose",        &state::m_Pose, member_enum_span<pose_kind_v>, member_help<"What the state plays: one Clip; a Blend space (clips placed by one or two inputs, blended where the inputs are - a speed, a direction); or Sub-states (its own table of states, double-click the row to open it)">>
        , obj_member<"BlendSpace",  +[](state&, bool, std::string&) {}, member_flags<flags::DONT_SAVE>     // (shown only: the editor draws the space - its axes, its clips at their points, the preview's sample)
                    , member_help<"The clips at their points. Drag a point to move it; drag the white sample to preview another input value; right-click to add or delete a point">
                    , member_dynamic_flags<+[](const state& O) { xproperty::flags::type F{}; F.m_bDontShow = O.m_Pose != pose_kind::blend_space; return F; }> >
        , obj_member<"SubStates",   +[](state&, bool, std::string&) {}, member_flags<flags::DONT_SAVE>     // (shown only: the editor draws the child table's states and an Open button)
                    , member_help<"The states inside this one: entering it enters its start state; it can be left only when its active state's exit is open (Interrupted By still breaks in)">
                    , member_dynamic_flags<+[](const state& O) { xproperty::flags::type F{}; F.m_bDontShow = O.m_Pose != pose_kind::sub_states; return F; }> >
        , obj_member<"AxisX",       &state::m_AxisX, member_flags<flags::DONT_SHOW>>
        , obj_member<"AxisY",       &state::m_AxisY, member_flags<flags::DONT_SHOW>>
        , obj_member<"Points",      &state::m_Points, member_flags<flags::DONT_SHOW>>
        , obj_member<"AxisSmoothing", &state::m_AxisSmoothing
                    , member_help<"Seconds the blend's sample takes to follow its inputs (95 % of a change): a stick flicked from left to right glides through the clips between instead of snapping. 0 = the inputs at once">
                    , member_dynamic_flags<+[](const state& O) { xproperty::flags::type F{}; F.m_bDontShow = O.m_Pose != pose_kind::blend_space; return F; }> >
        , obj_member<"SubInitial",  &state::m_SubInitial, member_flags<flags::DONT_SHOW>>
        , obj_member<"SubFallback", &state::m_SubFallback, member_flags<flags::DONT_SHOW>>
        , obj_member<"SubColumns",  &state::m_SubColumns, member_flags<flags::DONT_SHOW>>
        , obj_member<"Name",        &state::m_Name>
        , obj_member<"Conditions",  &state::m_Conditions, member_flags<flags::DONT_SHOW>>
        , obj_member<"Exit",        &state::m_Exit, member_enum_span<exit_v>, member_flags<flags::DONT_SHOW>>
        , obj_member<"ExitMarker",  &state::m_ExitMarker, member_flags<flags::DONT_SHOW>>
        , obj_member<"ExitRhythm",  &state::m_ExitRhythm, member_flags<flags::DONT_SHOW>>
        , obj_member<"Length",      &state::m_Length, member_flags<flags::DONT_SHOW>>
        , obj_member<"RequestsWhileHeld", &state::m_WhileClosed, member_enum_span<while_closed_v>, member_help<"A state that wins while the exit is closed: Expire = asked again when it opens; Latch = kept and taken when it opens">>
        , obj_member<"BreakLock",   &state::m_BreakLock, member_flags<flags::DONT_SHOW>>
        , obj_member<"InterruptedBy", +[](state&, bool, std::string&) {}, member_flags<flags::DONT_SAVE>     // (shown only: the editor draws the states' names; BreakLock holds them)
                    , member_help<"States that may take over even while this one waits for its exit (a fall, a hit)">
                    , member_dynamic_flags<+[](const state& O) { xproperty::flags::type F{}; F.m_bDontShow = O.m_Exit == st::exit_kind::immediate; return F; }> >
        , obj_member<"Clip",        &state::m_Clip, member_help<"The clip of the package the state plays: pick it from the package's clips">
                    , member_dynamic_flags<+[](const state& O) { xproperty::flags::type F{}; F.m_bDontShow = O.m_Pose != pose_kind::clip; return F; }> >
        , obj_member<"Loop",        &state::m_bLoop, member_help<"The clip (a blend space: its clips) repeats while the state is active">
                    , member_dynamic_flags<+[](const state& O) { xproperty::flags::type F{}; F.m_bDontShow = O.m_Pose == pose_kind::sub_states; return F; }> >
        , obj_member<"StartInStep", &state::m_StartInStep, member_help<"Where the clip starts when the state is entered: at its start, or in step with a rhythm channel (the same phase of that foot the previous clip had, so the stride carries on), or pose matched (the frame whose pose, and where it is heading, is nearest the character's now)">>
        , obj_member<"BlendIn",     &state::m_BlendIn, member_help<"Seconds the switch INTO this state takes to settle: the previous motion carries on and fades into this state's (inertialization). 0 = a cut">>
        , obj_member<"BlendHow",    &state::m_BlendHow, member_enum_span<blend_how_v>, member_help<"Inertialize (default): the previous motion carries on and fades out, from any pose. Crossfade: the previous clip keeps playing and is mixed into this one (very different poses: lying -> standing)">>
        , obj_member<"BlendFrom",   &state::m_BlendFrom, member_help<"Exceptions to Blend In: coming from these states the blend takes its own time (a landing from a fall, faster)">>
        , obj_member<"OnEnter",     +[](state&, bool, std::string&) {}, member_flags<flags::DONT_SAVE>     // (shown only: a function of the Locomotion's Script, For "<path> OnEnter")
                    , member_help<"What the game runs when the table switches INTO this state (a parent's before its child's): a function of the Locomotion's Script, a System on the Locomotion that writes its inputs (e.g. clears a Jump trigger). The preview lists the events; it does not run scripts">>
        , obj_member<"OnExit",      +[](state&, bool, std::string&) {}, member_flags<flags::DONT_SAVE>
                    , member_help<"What the game runs when the table switches OUT of this state (on the decision, not at the blend's end; a child's before its parent's): a function of the Locomotion's Script">>
        , obj_member<"OnUpdate",    +[](state&, bool, std::string&) {}, member_flags<flags::DONT_SAVE>
                    , member_help<"What the game runs every frame this state is active (a parent's while any of its children is): a function of the Locomotion's Script">>
        , obj_member<"WhenInterrupting", &state::m_WhenInterrupting, member_enum_span<on_interrupt_v>, member_help<"Entering this state while the previous switch still blends: Blend from what is shown, Cut (no blend), or Wait for that blend to end (Interrupted By states still break in)">>
        )
    };
    XPROPERTY_REG(state)

    // A named marker -> the id the runtime signals (ponytail: a name hash; markers get stable ids with the timeline tracks)
    inline std::uint32_t MarkerId(std::string_view Name) noexcept
    {
        std::uint32_t H = 2166136261u; for (unsigned char c : Name) H = (H ^ c) * 16777619u; return Name.empty() ? 0 : (H ? H : 1);
    }

    // The marker id a named exit waits for: its clip event's, or its rhythm channel's touch-down (channel ids and event names never collide: '#')
    inline std::uint32_t ExitMarkerId(const state& S) noexcept { return S.m_ExitRhythm ? MarkerId("#touchdown" + std::to_string(S.m_ExitRhythm)) : MarkerId(S.m_ExitMarker); }

    struct descriptor : xresource_pipeline::descriptor::base
    {
        using parent = xresource_pipeline::descriptor::base;

        void SetupFromSource(std::string_view FileName) override {}

        void Validate(std::vector<std::string>& Errors) const noexcept override
        {
            if (!m_Bundle.empty() && m_Ragdoll.empty()) Errors.push_back("A trained controller's Bundle is set but its Ragdoll is not: a controller is trained on one body");
            for (auto& S : m_States)
            {
                if (S.m_Parent && (FindState(S.m_Parent) < 0 || m_States[std::size_t(FindState(S.m_Parent))].m_Pose != pose_kind::sub_states)) Errors.push_back("State " + S.m_Name + ": it is inside a state that is gone or no longer has sub-states");
                if (Depth(S.m_Id) < 0) Errors.push_back("State " + S.m_Name + ": its sub-states loop back to it");
                if (S.m_Pose == pose_kind::blend_space && (S.m_Points.empty() || FindInput(S.m_AxisX) < 0)) Errors.push_back("State " + S.m_Name + ": a blend space needs an input on its X axis and at least one clip");
                for (auto& C : S.m_Conditions) if (FindInput(C.m_Input) < 0) Errors.push_back("State " + S.m_Name + ": a condition tests an input that does not exist");
                if (S.m_Exit == st::exit_kind::named && S.m_ExitMarker.empty() && !S.m_ExitRhythm) Errors.push_back("State " + S.m_Name + ": exits on a marker but names no clip event or rhythm channel");
                if (S.m_ExitRhythm && [&] { for (auto& R : m_Rhythms) if (R.m_Id == S.m_ExitRhythm) return false; return true; }()) Errors.push_back("State " + S.m_Name + ": exits on a rhythm channel the subject no longer has");
            }
        }

        int FindInput(std::uint32_t Id) const noexcept { for (int i = 0; i < int(m_Inputs.size()); ++i) if (m_Inputs[i].m_Id == Id) return i; return -1; }
        int FindState(std::uint32_t Id) const noexcept { for (int i = 0; i < int(m_States.size()); ++i) if (m_States[i].m_Id == Id) return i; return -1; }

        // The rows of one table (a sub-state's id, 0: the top table), in order: indices into m_States
        std::vector<int> Rows(std::uint32_t Parent) const { std::vector<int> V; for (int i = 0; i < int(m_States.size()); ++i) if (m_States[std::size_t(i)].m_Parent == Parent) V.push_back(i); return V; }
        // How deep a state sits (0: the top table); -1: its parents loop
        int Depth(std::uint32_t Id) const noexcept
        {
            int d = 0; for (int i = FindState(Id); i >= 0 && m_States[std::size_t(i)].m_Parent; i = FindState(m_States[std::size_t(i)].m_Parent)) if (++d > 32) return -1;
            return d;
        }

        xanimation::state::table ToTable() const
        {
            st::table T = Level(0, 0);
            for (auto& I : m_Inputs) T.m_Inputs.push_back({ I.m_Id, I.m_Name, I.m_Type, I.m_Default });
            return T;
        }
        // One table: a sub-state's rows (the same rules as the top table's; the cells index the top table's inputs)
        st::table Level(std::uint32_t Parent, int Deep) const
        {
            st::table T; const auto R = Rows(Parent);
            for (int r = 0; r < int(R.size()); ++r)         // the row order is the priority: the top row wins
            {
                auto& S = m_States[std::size_t(R[std::size_t(r)])];
                st::state_def D{ S.m_Id, S.m_Name, int(R.size()) - r, {}, S.m_Exit, ExitMarkerId(S), S.m_Length, S.m_WhileClosed, S.m_BreakLock };
                for (auto& C : S.m_Conditions) if (const int i = FindInput(C.m_Input); i >= 0) D.m_When.push_back({ i, C.m_Op, C.m_A, C.m_B });
                D.m_bWaitBlend = S.m_WhenInterrupting == on_interrupt::wait;
                if (S.m_Pose == pose_kind::sub_states && Deep < 32 && !Rows(S.m_Id).empty()) D.m_Sub.push_back(Level(S.m_Id, Deep + 1));
                T.m_States.push_back(std::move(D));
            }
            const std::uint32_t Ini = Parent ? (FindState(Parent) >= 0 ? m_States[std::size_t(FindState(Parent))].m_SubInitial : 0) : m_Initial;
            const std::uint32_t Fb  = Parent ? (FindState(Parent) >= 0 ? m_States[std::size_t(FindState(Parent))].m_SubFallback : 0) : m_Fallback;
            T.m_Initial = Ini && T.Find(Ini) >= 0 ? Ini : (T.m_States.empty() ? 0 : T.m_States.front().m_Id);
            T.m_Fallback = Fb && T.Find(Fb) >= 0 ? Fb : 0;
            return T;
        }

        // A blend space's weights at these input values (by input index): one per point
        void BlendWeights(const state& S, std::span<const float> Values, std::vector<float>& W) const { BlendWeightsAt(S, BlendSample(S, Values), W); }
        // where a blend space samples at these input values (by input index), before its axis smoothing
        xanimation::blend_space::point BlendSample(const state& S, std::span<const float> Values) const
        {
            const int x = FindInput(S.m_AxisX), y = FindInput(S.m_AxisY);
            return { x >= 0 && x < int(Values.size()) ? Values[std::size_t(x)] : 0.0f, y >= 0 && y < int(Values.size()) ? Values[std::size_t(y)] : 0.0f };
        }
        void BlendWeightsAt(const state& S, xanimation::blend_space::point At, std::vector<float>& W) const
        {
            W.assign(S.m_Points.size(), 0.0f); if (S.m_Points.empty()) return;
            std::vector<xanimation::blend_space::point> P; for (auto& B : S.m_Points) P.push_back({ B.m_X, S.m_AxisY ? B.m_Y : 0.0f });
            xanimation::blend_space::Weights(P, At, W);
        }

        // the subject (anything with a rig or a body)
        skeleton_ref                m_Skeleton  = {};
        geom_skin_ref               m_Preview   = {};
        anim_package_ref            m_Package   = {};
        visual_script_ref           m_Script    = {};       // its one Visual Script (R240): the states' OnEnter / OnExit / OnUpdate are functions in it
        // the decision table (people edit it in the editor's Conditions panel; the property view hides it)
        std::vector<input>          m_Inputs;
        std::vector<rhythm_channel> m_Rhythms;              // the subject's rhythm channels (R238)
        std::vector<std::uint32_t>  m_Columns;              // the inputs the table shows as condition columns, in order (a subset the user picks, R234)
        std::vector<state>          m_States;
        std::uint32_t               m_Initial   = 0;
        std::uint32_t               m_Fallback  = 0;
        std::uint32_t               m_NextId    = 1;    // ids handed out to new conditions and states
        // a trained physics controller (optional)
        xrsc::ragdoll   m_Ragdoll   = {};       // the body it was trained on
        std::wstring    m_Bundle    = {};       // project-relative folder of the trainer's export
        std::string     m_Recipe    = {};       // how it was trained (checkpoint, skill base, knobs): shown, not used

        XPROPERTY_VDEF
        ( "LocomotionController", descriptor
        , obj_member<"Skeleton",   &descriptor::m_Skeleton, member_help<"The subject's skeleton (none for a subject moved only by physics or curves)">>
        , obj_member<"Preview",    &descriptor::m_Preview,  member_help<"The mesh shown in the editor's preview">>
        , obj_member<"Package",    &descriptor::m_Package,  member_help<"The animation package the states' clips come from">>
        , obj_member<"Script",     &descriptor::m_Script,   member_help<"The Locomotion's Visual Script: its states' OnEnter / OnExit / OnUpdate are functions in it, each labelled with its state and event (a state's Add in Local Props makes it). Code shared with other Locomotions: functions of other scripts">>
        , obj_member<"Inputs",     &descriptor::m_Inputs,   member_flags<flags::DONT_SHOW>>
        , obj_member<"Columns",    &descriptor::m_Columns,  member_flags<flags::DONT_SHOW>>
        , obj_member<"Rhythms",    &descriptor::m_Rhythms,  member_help<"The subject's rhythm channels: each effector whose touch-downs pace it (a foot, a paw). A state can start in step with one">>
        , obj_member<"States",     &descriptor::m_States,   member_flags<flags::DONT_SHOW>>
        , obj_member<"Initial",    &descriptor::m_Initial,  member_flags<flags::DONT_SHOW>>
        , obj_member<"Fallback",   &descriptor::m_Fallback, member_flags<flags::DONT_SHOW>>
        , obj_member<"NextId",     &descriptor::m_NextId,   member_flags<flags::DONT_SHOW>>
        , obj_member<"Ragdoll",    &descriptor::m_Ragdoll,  member_help<"A trained physics controller: the Ragdoll (body) it was trained on">>
        , obj_member<"Bundle",     &descriptor::m_Bundle,   member_help<"A trained physics controller: project-relative folder of the trainer's export (student.bin, prior.bin, dec.bin, policy.json, stance.txt, gains.txt)">>
        , obj_member<"Recipe",     &descriptor::m_Recipe,   member_help<"How it was trained (checkpoint, skill base, settings): for people, the compile ignores it">>
        )
    };
    XPROPERTY_VREG(descriptor)

    struct factory final : xresource_pipeline::factory_base
    {
        using xresource_pipeline::factory_base::factory_base;

        std::unique_ptr<xresource_pipeline::descriptor::base> CreateDescriptor(void) const noexcept override { return std::make_unique<descriptor>(); }
        xresource::type_guid        ResourceTypeGUID(void) const noexcept override { return resource_type_guid_v; }
        const char*                 ResourceTypeName(void) const noexcept override { return "LocomotionController"; }
        const xproperty::type::object& ResourceXPropertyObject(void) const noexcept override { return *xproperty::getObjectByType<descriptor>(); }
    };

    inline static factory g_Factory{};
}

#endif
