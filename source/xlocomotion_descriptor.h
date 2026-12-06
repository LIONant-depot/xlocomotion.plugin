#ifndef XLOCOMOTION_DESCRIPTOR_H
#define XLOCOMOTION_DESCRIPTOR_H
#pragma once

// What the user edits and saves for a Locomotion (the resource type keeps its id and file name, "LocomotionController"): the SUBJECT it
// moves (anything with a rig or a body: a walker, a car, a door), its CONDITIONS (the inputs), its STATES (the decision table: when each
// state may play, its exit, its pose source) and, optional, a trained physics controller (Ragdoll + Bundle: the compiler checks the bundle
// against that body and packs it). The state table is xanimation::state's; ToTable() turns this into it. Ids are stable; names are for people.
#include "dependencies/xresource_pipeline_v2/source/xresource_pipeline.h"
#include "dependencies/xAnimation/source/state/xanimation_state_table.h"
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

    namespace st = xanimation::state;
    static constexpr auto cond_type_v = std::array
    { xproperty::settings::enum_item("Bool",    st::cond_type::boolean)
    , xproperty::settings::enum_item("Number",  st::cond_type::number)
    , xproperty::settings::enum_item("Trigger", st::cond_type::trigger)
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

    struct condition
    {
        std::uint32_t   m_Id = 0;
        std::string     m_Name;
        st::cond_type   m_Type = st::cond_type::number;
        float           m_Default = 0;
        std::string     m_Unit;                 // shown next to the value (m/s, deg); empty for a bool
        XPROPERTY_DEF
        ( "Condition", condition
        , obj_member<"Id",      &condition::m_Id, member_flags<flags::SHOW_READONLY>>
        , obj_member<"Name",    &condition::m_Name>
        , obj_member<"Type",    &condition::m_Type, member_enum_span<cond_type_v>>
        , obj_member<"Default", &condition::m_Default>
        , obj_member<"Unit",    &condition::m_Unit>
        )
    };
    XPROPERTY_REG(condition)

    struct cell
    {
        std::uint32_t   m_Condition = 0;        // the condition's id
        st::op          m_Op = st::op::any;
        float           m_A = 0, m_B = 0;
        XPROPERTY_DEF
        ( "Cell", cell
        , obj_member<"Condition", &cell::m_Condition>
        , obj_member<"Op",        &cell::m_Op, member_enum_span<op_v>>
        , obj_member<"A",         &cell::m_A>
        , obj_member<"B",         &cell::m_B, member_help<"Between: the upper end">>
        )
    };
    XPROPERTY_REG(cell)

    struct state
    {
        std::uint32_t               m_Id = 0;
        std::string                 m_Name;
        int                         m_Priority = 0;
        std::vector<cell>           m_When;
        st::exit_kind               m_Exit = st::exit_kind::immediate;
        std::string                 m_ExitMarker;           // named: the marker (a timeline event) that opens the exit
        float                       m_Length = 0;           // at its end: seconds
        st::while_closed            m_WhileClosed = st::while_closed::expire;
        std::vector<std::uint32_t>  m_BreakLock;            // state ids that may interrupt while the exit is closed
        std::string                 m_Clip;                 // the pose source (a clip of the package by name; blend trees, matching sets come later)
        bool                        m_bLoop = true;
        XPROPERTY_DEF
        ( "State", state
        , obj_member<"Id",          &state::m_Id, member_flags<flags::SHOW_READONLY>>
        , obj_member<"Name",        &state::m_Name>
        , obj_member<"Priority",    &state::m_Priority, member_help<"Among the states whose cells all hold, the highest priority wins; equal ones by the table's order">>
        , obj_member<"When",        &state::m_When>
        , obj_member<"Exit",        &state::m_Exit, member_enum_span<exit_v>, member_help<"When the subject may leave this state for another that wins">>
        , obj_member<"ExitMarker",  &state::m_ExitMarker, member_help<"On a named marker: the timeline event that opens the exit (e.g. Stop Complete)">>
        , obj_member<"Length",      &state::m_Length, member_help<"At its end: seconds in the state">>
        , obj_member<"WhileClosed", &state::m_WhileClosed, member_enum_span<while_closed_v>, member_help<"A state that wins while the exit is closed: Expire = asked again when it opens; Latch = kept and taken when it opens">>
        , obj_member<"BreakLock",   &state::m_BreakLock, member_help<"States that may interrupt this one even while its exit is closed (a fall, a hit)">>
        , obj_member<"Clip",        &state::m_Clip>
        , obj_member<"Loop",        &state::m_bLoop>
        )
    };
    XPROPERTY_REG(state)

    // A named marker -> the id the runtime signals (ponytail: a name hash; markers get stable ids with the timeline tracks)
    inline std::uint32_t MarkerId(std::string_view Name) noexcept
    {
        std::uint32_t H = 2166136261u; for (unsigned char c : Name) H = (H ^ c) * 16777619u; return Name.empty() ? 0 : (H ? H : 1);
    }

    struct descriptor : xresource_pipeline::descriptor::base
    {
        using parent = xresource_pipeline::descriptor::base;

        void SetupFromSource(std::string_view FileName) override {}

        void Validate(std::vector<std::string>& Errors) const noexcept override
        {
            if (!m_Bundle.empty() && m_Ragdoll.empty()) Errors.push_back("A trained controller's Bundle is set but its Ragdoll is not: a controller is trained on one body");
            for (auto& S : m_States)
            {
                for (auto& C : S.m_When) if (FindCondition(C.m_Condition) < 0) Errors.push_back("State " + S.m_Name + ": a cell names a condition that does not exist");
                if (S.m_Exit == st::exit_kind::named && S.m_ExitMarker.empty()) Errors.push_back("State " + S.m_Name + ": exits on a named marker but names none");
            }
        }

        int FindCondition(std::uint32_t Id) const noexcept { for (int i = 0; i < int(m_Conditions.size()); ++i) if (m_Conditions[i].m_Id == Id) return i; return -1; }

        xanimation::state::table ToTable() const
        {
            st::table T;
            for (auto& C : m_Conditions) T.m_Conditions.push_back({ C.m_Id, C.m_Name, C.m_Type, C.m_Default });
            for (auto& S : m_States)
            {
                st::state_def D{ S.m_Id, S.m_Name, S.m_Priority, {}, S.m_Exit, MarkerId(S.m_ExitMarker), S.m_Length, S.m_WhileClosed, S.m_BreakLock };
                for (auto& C : S.m_When) if (const int i = FindCondition(C.m_Condition); i >= 0) D.m_When.push_back({ i, C.m_Op, C.m_A, C.m_B });
                T.m_States.push_back(std::move(D));
            }
            T.m_Initial = m_Initial ? m_Initial : (m_States.empty() ? 0 : m_States.front().m_Id); T.m_Fallback = m_Fallback;
            return T;
        }

        // the subject (anything with a rig or a body)
        skeleton_ref                m_Skeleton  = {};
        geom_skin_ref               m_Preview   = {};
        anim_package_ref            m_Package   = {};
        // the decision table
        std::vector<condition>      m_Conditions;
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
        , obj_member<"Conditions", &descriptor::m_Conditions>
        , obj_member<"States",     &descriptor::m_States>
        , obj_member<"Initial",    &descriptor::m_Initial,  member_help<"The state the subject starts in (its id); 0 = the first state">>
        , obj_member<"Fallback",   &descriptor::m_Fallback, member_help<"The state taken when no state's cells hold (its id); 0 = the active state holds">>
        , obj_member<"NextId",     &descriptor::m_NextId,   member_flags<flags::SHOW_READONLY>>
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
