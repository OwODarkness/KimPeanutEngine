#pragma once

#include "command/command_declaration.h"
#include "engine/editor/ui/editor_workspace_commands.commands.generated.h"

KP_COMMAND(WorkspaceQuery, Name("editor.workspace.query"), Provider("EditorWorkspace"),
    Description("Return current workspace splits, panels, and persistence file"), Category(Debug), Thread(Game),
    Flags(AgentAllowed, LuaAllowed), Registration(ProviderAttached),
    Arguments())

KP_COMMAND(WorkspaceSettings, Name("editor.workspace.settings.open"), Provider("EditorWorkspace"),
    Description("Open the Workspace Settings panel"), Category(Debug), Thread(Game),
    Flags(AgentAllowed, MutatesState), Registration(ProviderAttached),
    Arguments())

KP_COMMAND(WorkspaceSplit, Name("editor.workspace.split.set"), Provider("EditorWorkspace"),
    Description("Set a workspace split ratio between 0 and 1"), Category(Debug), Thread(Game),
    Flags(AgentAllowed, MutatesState), Registration(ProviderAttached),
    Arguments(Arg(id, String, Required), Arg(fraction, Float, Required)))

KP_COMMAND(WorkspacePanel, Name("editor.workspace.panel.set_visibility"), Provider("EditorWorkspace"),
    Description("Set a workspace panel's visibility"), Category(Debug), Thread(Game),
    Flags(AgentAllowed, MutatesState), Registration(ProviderAttached),
    Arguments(Arg(id, String, Required), Arg(open, Boolean, Required)))

KP_COMMAND(WorkspaceLock, Name("editor.workspace.lock.set"), Provider("EditorWorkspace"),
    Description("Set a dock lock by region ID or a floating-panel lock by panel ID"), Category(Debug), Thread(Game),
    Flags(AgentAllowed, MutatesState), Registration(ProviderAttached),
    Arguments(Arg(id, String, Required), Arg(locked, Boolean, Required)))

KP_COMMAND(WorkspaceMove, Name("editor.workspace.panel.move"), Provider("EditorWorkspace"),
    Description("Move a workspace panel to a dock or float it"), Category(Debug), Thread(Game),
    Flags(AgentAllowed, MutatesState), Registration(ProviderAttached),
    Arguments(Arg(id, String, Required), Arg(location, String, Required)))

KP_COMMAND(WorkspaceSave, Name("editor.workspace.save"), Provider("EditorWorkspace"),
    Description("Persist the current workspace layout"), Category(Debug), Thread(Game),
    Flags(AgentAllowed, MutatesState), Registration(ProviderAttached),
    Arguments())

KP_COMMAND(WorkspaceReset, Name("editor.workspace.reset"), Provider("EditorWorkspace"),
    Description("Restore default splits, panel placements, and visibility"), Category(Debug), Thread(Game),
    Flags(AgentAllowed, MutatesState), Registration(ProviderAttached),
    Arguments())

KP_COMMAND(ViewportFullscreen, Name("editor.viewport.fullscreen"), Provider("EditorWorkspace"),
    Description("Show only the scene render target in the editor window or restore the workspace"),
    Category(Debug), Thread(Game), Flags(AgentAllowed, MutatesState), Registration(ProviderAttached),
    Arguments(Arg(enabled, Boolean, Required)))
