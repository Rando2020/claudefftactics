"""Puts the aim arena in the level that is open in the editor, ready for Play In Editor.

Run it from the editor: Tools > Execute Python Script, or `py Tools/setup_aim_arena.py` in the console.
It adds the aim arena (path preview and spell FX bridge already bound to each other) and the tactical camera, and sets
this level's game mode. Milestone 1 effects and sounds are plugged in if they exist. It saves nothing: close without
saving to undo.
"""
import unreal

SPELL_COLOUR = unreal.LinearColor(1.0, 0.42, 0.08, 1.0)
FX_SLOTS = {
    "arc_effect": "/Game/VFX/Aim/NS_SpellTrajectory_Arc",
    "aim_tick_sound": "/Game/Audio/Aim/MS_SpellAim_Tick",
    "pause_loop_sound": "/Game/Audio/Aim/MS_TacticalPause_Loop",
}


def one_of(actors, actor_class, label):
    actor = next((a for a in actors.get_all_level_actors() if isinstance(a, actor_class)), None)
    if actor is None:
        actor = actors.spawn_actor_from_class(actor_class, unreal.Vector(0, 0, 0))
    if actor is None:
        unreal.log_error("Aim arena: could not add %s. Is the project built from this branch?" % label)
    else:
        actor.set_actor_label(label)
    return actor


def main():
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if not world:
        unreal.log_error("Aim arena: open a level first.")
        return
    if world.get_name() == "Battle":
        unreal.log_error("Aim arena: this is the real battle map. Use File > New Level > Empty Level instead.")
        return

    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    arena = one_of(actors, unreal.SFAimArena, "AimArena")
    camera = one_of(actors, unreal.SFCameraPawn, "TacticalCamera")
    if arena is None or camera is None:
        return
    camera.set_editor_property("auto_possess_player", unreal.AutoReceiveInput.PLAYER0)
    arena.set_editor_property("caster_tile", unreal.IntPoint(1, 5))
    arena.set_editor_property("dummies", [unreal.IntPoint(8, 5), unreal.IntPoint(9, 9), unreal.IntPoint(5, 1)])
    arena.set_editor_property("ricochet_bounces", 3)

    aim = arena.get_editor_property("aim")
    aim.set_editor_property("blast_radius", 1)
    aim.set_editor_property("lob_rise", 220.0)
    aim.set_editor_property("primary_color", SPELL_COLOUR)
    aim.set_editor_property("show_debug", True)

    fx = arena.get_editor_property("fx")
    for slot, path in FX_SLOTS.items():
        if unreal.EditorAssetLibrary.does_asset_exist(path):
            fx.set_editor_property(slot, unreal.load_asset(path))
        else:
            unreal.log("Aim arena: %s does not exist yet, so %s stays empty." % (path, slot))

    world.get_world_settings().set_editor_property("default_game_mode", unreal.SFAimGameMode.static_class())
    unreal.log("Aim arena ready. Press Play. Nothing has been saved.")


main()
