"""Puts the aim arena in the level that is open in the editor, ready for Play In Editor.

Run it from the editor: Tools > Execute Python Script, or `py Tools/setup_aim_arena.py` in the console.
It adds one actor and sets this level's game mode. It saves nothing: close without saving to undo.
"""
import unreal

SPELL_COLOUR = unreal.LinearColor(1.0, 0.42, 0.08, 1.0)


def main():
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if not world:
        unreal.log_error("Aim arena: open a level first.")
        return
    if world.get_name() == "Battle":
        unreal.log_error("Aim arena: this is the real battle map. Use File > New Level > Empty Level instead.")
        return

    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    arena = next((a for a in actors.get_all_level_actors() if isinstance(a, unreal.SFAimArena)), None)
    if arena is None:
        arena = actors.spawn_actor_from_class(unreal.SFAimArena, unreal.Vector(0, 0, 0))
    if arena is None:
        unreal.log_error("Aim arena: could not add the arena. Is the project built from this branch?")
        return
    arena.set_actor_label("AimArena")
    arena.set_editor_property("caster_tile", unreal.IntPoint(1, 5))
    arena.set_editor_property("dummies", [unreal.IntPoint(8, 5), unreal.IntPoint(9, 9), unreal.IntPoint(5, 1)])
    arena.set_editor_property("ricochet_bounces", 3)

    aim = arena.get_editor_property("aim")
    aim.set_editor_property("blast_radius", 1)
    aim.set_editor_property("lob_rise", 220.0)
    aim.set_editor_property("primary_color", SPELL_COLOUR)
    aim.set_editor_property("show_debug", True)

    world.get_world_settings().set_editor_property("default_game_mode", unreal.SFAimGameMode.static_class())
    unreal.log("Aim arena ready. Press Play. Nothing has been saved.")


main()
