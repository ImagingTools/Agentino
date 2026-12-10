# Agent-Managed Service Topology

## Motivation

Previously, the service topology of all agents was managed exclusively by the central
Agentino server. If the connection to the server was lost, an agent had no view of the
topology of its own services and their dependencies.

With this architecture the **agent server is the source of truth for its own services**:
each agent can resolve and provide the topology of its own services even if the central
Agentino server is not available. The central server queries this information and
visualizes the overall topology of all agents.

## Responsibilities

| Component | Responsibility |
|---|---|
| Agent server | Source of truth for its own services and their topology. Persists the service collection locally (`ServicesSettings.xml`) and the local topology layout (`TopologyCollection.xml`). Answers `GetTopology`/`SaveTopology` for its own services. |
| Agentino server | Aggregator/cache. Mirrors the service data of all agents in its `AgentCollection`, visualizes the overall topology, and marks services of offline agents. |

## Components

### Agent side

- `agentinodata::CServiceCompositeInfoBase` — shared topology-resolution logic.
- `agentinodata::CAgentServiceCompositeInfoComp` — agent-local `IServiceCompositeInfo`.
- `agentgql::CAgentTopologyControllerComp` — `GetTopology`/`SaveTopology` for own services; sets `agentOnline=true`.
- Dual notifiers on `ServiceCollection`:
  - `LocalServiceCollectionSubscriberController` → `OnServicesCollectionChanged` (agent GUI, WebSocket server).
  - `RemoteServiceCollectionSubscriberController` → `OnAgentServicesCollectionChanged` (central server, WebSocket client).

### Server side

- `agentinogql::CTopologyControllerComp` — overall topology from mirror; `agentOnline` + offline icons.
- `agentinogql::CServiceControllerProxyComp` — mutations forward to agent first; implements `IServiceCollectionSynchronizer`.
- `agentinogql::CSubscriptionControllerComp` — per-agent status + collection subscriptions; reconciles mirror on push.
- `agentinogql::CAgentCollectionControllerComp` — on every AgentAdd/(re)connect (500ms timer): **full** `SyncAgentServicesInMirror` then status refresh.

## Synchronisation channels

| Channel | Direction | When |
|---|---|---|
| Proxy GQL mutations | Server GUI → Agent → Mirror | Add/Update/Remove/Start/Stop… |
| Push `OnAgentServicesCollectionChanged` | Agent → Server mirror | Online insert/update/remove on agent |
| Full reconcile `SyncAgentServicesInMirror` | Server pulls agent `ServicesList` + `GetService` | Every (re)connect |
| Status `OnAgentServiceStatusChanged` | Agent → Server status collection | Live status |
| GUI `OnServicesCollectionChanged` / `OnAgentStatusChanged` | Server → Topology UI | Mirror/status/online changes |

## Offline behavior

- **Agent without central server**: answers local `GetTopology`/`SaveTopology`; deps on other agents = warning.
- **Server with offline agent**: last known mirror; `agentOnline=false`, status `UNDEFINED`, Alert/Warning icons. Services remain until purged.

## Topology UI (`TopologyPage.qml`)

- Shared by server and agent apps.
- **New service**: server → agent picker (`Agents` document service); agent → create without picker/`clientid`.
- Live refresh: `OnServicesCollectionChanged`, `OnTopologyChanged`, `OnAgentStatusChanged`, `OnServiceStatusChanged` (respects `m_agentOnline`).

## Topology groups (composite nodes, server only)

`GetTopology` returns a tree of nodes (`Service` with `nodeType` / `isComposite` / `parentId`):

| `nodeType` | Composite | Default `parentId` |
|---|---|---|
| `AGENT` | yes | root (empty) |
| `SERVICE` | no | its agent |
| `GROUP` (user-defined) | yes | root (empty) |

- A user group is a `TopologyCollection` element of type `TopologyGroup`
  (`agentinodata::CTopologyGroup`: position + IDs of its direct members, name = element name).
  Membership in a group overrides the default parent; a node belongs to one group only.
- Mutations of `CTopologyControllerComp`: `CreateTopologyGroup`, `MoveTopologyNodes`
  (empty target = back to the default parent), `RemoveTopologyGroup` (members move one level up),
  `RenameTopologyGroup` (element name). Services are renamed by the client like the service editor
  saves them (`GetService` + `UpdateService` with the new name, forwarded to the owning agent).
  Cycles are rejected. Positions of agents/groups are saved by `SaveTopology` like services.
- Views (ways of grouping): `viewId` in `GetTopology`/`SaveTopology`/`CreateTopologyGroup`/
  `MoveTopologyNodes`; `GetTopologyViews`, `CreateTopologyView`, `RemoveTopologyView`,
  `RemoveFromTopologyView` (removes services from a user view and from its groups; the services
  are not deleted), `AddToTopologyView` (adds services to the view, at the root level or into a
  group of the view). `GetTopology` of a user view lists the services not in the view in
  `availableServices`.
  The default view (empty `viewId`, "Agents") is the agent grouping above. A user view is a
  `TopologyCollection` element of type `TopologyView` (`agentinodata::CTopologyView`: IDs of its
  groups + IDs of the services shown in it (empty for a new view) + positions of the services in
  this view); it has
  no agent nodes, its root shows its services not in a group, groups may mix services of different
  agents. Groups listed in no view
  belong to the default view. `RemoveTopologyView` only marks the view as removed (element
  description `#removed`, so the serialized view data keeps its format; the view is kept with its
  groups, not listed and not shown) and `RestoreTopologyView` restores it, so
  that the removal can be undone. UI: the "Views" panel of
  `TopologyPage` (MenuPanelButton items, filter field, Add/Remove buttons and context menu); hidden
  in the agent app. `GetTopologyViews` returns `nodeNames` of every view (its services as
  "service@agent" and its groups) and `agentsViewNodeNames` (agents, services and groups of the
  default view); the filter matches the view name or any of these names.
- Removal commands of `TopologyPage`: `Remove` deletes a group or, in a user view, calls
  `RemoveFromTopologyView` for a service; `RemoveService` deletes the service physically
  (`RemoveElements` through its agent) and is enabled only for a service of the default view
  (inside an agent or a group; in the agent app — for any service). `AddToView` ("Add services to
  view", toolbar only) opens a filterable check list of `availableServices` of the current user view.
- Draft, Undo/Redo, Save: the view is edited locally. `TopologyViewModel` keeps the state of the view
  as loaded (`baseState`) and the draft (`currentState`): `{viewId, nodes: {id: {nodeType, parentId,
  agentId, x, y, name}}}` with all nodes of the view (services, agents, groups; the members of a
  group are the nodes with its ID as `parentId`). Moves, groups (new groups get IDs generated on the
  client), membership, Ungroup, group renaming and `AddToView`/`Remove` of a user view change the
  draft only; Undo/Redo switch between the states of the draft (snapshots, 50 steps). `Save` (toolbar,
  Ctrl+S) sends the whole view with one `SaveTopology`: positions of all nodes, `groups` (all groups
  of the view with `memberIds`) and, in a user view, `nodeIds` (its services). Given `groups`, the
  server replaces the groups of the view (not listed are removed, new IDs are created, names/positions/
  members updated; a node in several groups or nested cycles are rejected) and the services of a
  user view; without `groups` only positions are stored (the agent ignores them). `GetTopology` of a
  user view returns `availableServiceNodes` (full nodes of `availableServices`), so that services
  added to the draft are drawn before the save. Reloads (subscriptions, navigation) are merged into
  the draft (three-way: nodes added/removed on the server are added/removed, a property takes the
  server value unless it was changed in the draft; the history snapshots are merged the same way).
  Switching to another view with unsaved changes asks Save / Discard / Cancel; the draft steps of the
  history are dropped then. Creating and removing views are not a part of a draft — they are applied
  on the server at once — but are steps of the same Undo/Redo history (`{type: "view", action,
  viewId}` besides the draft steps `{type: "state", state}`): undo of a creation and redo of a removal
  call `RemoveTopologyView`, the others `RestoreTopologyView` (the restored view is shown); Undo/Redo
  are disabled while such a step runs, a failed step stays in its stack. Not in the history (applied
  at once): service renaming (owned by the agent), physical removal of services, Start/Stop. The agent app has no `Save` command: every change is saved at once
  (`TopologyViewModel.autoSave`). `Save`/`Undo`/`Redo` commands (Ctrl+S, Ctrl+Z, Ctrl+Shift+Z/Ctrl+Y)
  of the server `TopologyPage.acc`.
- `CAgentTopologyControllerComp` does not support groups (the agent GUI shows its services flat).
- UI: `TopologyPage` navigates inside composite nodes (double click / Enter) with an ImtCore
  `StackView` of scheme levels and a `StackViewHeader` navigation panel (shown below the root level).
  Each level shows the children of its node (`groupId`, empty = root); only the shown level is
  refreshed, a level whose node disappeared is closed (back to its parent level).
  Links of the services are lifted to the shown level on the client (`computeLevelLinks`): each end
  is replaced by the shown node containing it, and the links not drawn from `links` of the shown
  services are passed to `SchemeView.extraLinks` (ImtCore) as `{fromId, toId}`. Links that cannot
  be drawn on the level (the other service is outside of it or not in the view) are shown as a link
  icon of the service with a tooltip (`computeLinkHints` → `SchemeView.linkHints`).
- Drag and drop into a group: `SchemeView.dropTargetFilter` (ImtCore) enables dropping a dragged
  object onto an accepted object (the target blinks after `dropArmDelay`; a release over it emits
  `objectDropped`; Escape/leaving cancel); `TopologyPage` accepts the groups allowed by
  `canAddToGroup` and moves the nodes into the group in the draft (one history step); the drag
  position is not taken, inside the group the node keeps its last position.
- Selection: `SchemeView.selectedIds` (ImtCore) holds all selected tiles, `selectedIndex` the current
  one; Ctrl+click adds/removes a tile, Ctrl+drag draws a selection rectangle (the scheme is not
  panned; Escape cancels it and restores the previous selection), `selectionChanged` is emitted once
  per change; Ctrl+A (`SchemeView.selectAll`, disabled by the page while a dialog is open) selects all
  tiles of the shown level. Selected tiles are dragged (and dropped into a group) together. A selected tile is framed
  with the accent color and filled with it semi-transparently; groups have the same double frame
  color as services. `AddToGroup`, `RemoveFromGroup` ("Move to parent": one level up) and `Ungroup`
  apply to all selected tiles; Rename, Remove and the meta information need exactly one.
  `Start`, `Stop` and `Restart` ("Restart service") apply to all selected tiles when all of them are
  services (of online agents, not being updated): Start is shown while any of them is not running
  (stopped or failed) and starts those, Stop and Restart while any of them is running; Stop stops the
  running ones, Restart stops and starts the running ones and starts the others. `TopologyPage`
  processes the services one after another (`runServiceSteps`): each StartService/StopService request
  carries the `clientid` of the agent of its service; a restart waits for the stopped status of the
  service before starting it; a step not finished in 60 s is reported. The commands are hidden while
  the services are processed.
  `AddToGroup` without a group the tiles can be added to opens the "New group" dialog: the group is
  created (at the place of the top left selected tile) and the tiles are moved into it as one history
  step (`TopologyViewModel.createGroupWithNodes`).
  `Ungroup` (toolbar and context menu, user groups only, not agents) removes the selected groups from
  the draft — their members move to the level of the group, as `RemoveTopologyGroup` of the server
  does — as one history step (`TopologyViewModel.removeGroups`).
- Links: a click on a link selects it (`SchemeView.selectedLink`/`linkClicked`, drawn with the accent
  color); `TopologyPage` lists the services linked through it (`computeLinkInfo`: for a link between
  groups/agents every pair of services inside them) in a panel on the right, in place of the meta
  information; a click on a service name opens its page.

## Layout coordinates

`TopologyCollection` x/y are **local to each side** (server app vs agent app).  
They are **not** part of agent↔server service synchronisation and must not be synced.

## Detailed implementation plan

See `Docs/Architecture/ServiceSyncArchitecturePlan.md`.
