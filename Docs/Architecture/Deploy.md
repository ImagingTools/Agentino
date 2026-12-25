# Agentino deployment (post-architecture redesign)

## Processes

| Process | Role | Notes |
|---------|------|--------|
| **AgentinoServer** | Headless central server | GraphQL `Agentino/graphql`, enrollment, fleet projections |
| **AgentinoAgent** | Host agent | Service supervisor, pure outbound WS client + local WSS for GUI |
| **AgentinoClient** | Pure GUI client | Talks GraphQL to server (or agent for single-host) |
| **AgentinoClientServer** | Pure GUI (server no longer embedded) | Same as Client; run **AgentinoServer** separately |

## Ports (defaults)

| Side | HTTP | WebSocket |
|------|------|-----------|
| Server | 7111 | 7112 |
| Agent (local) | 7222 | 7223 |

## Enrollment

1. The agent id is `ClientId` in `AgentinoAgentSettings.xml`. If it is empty, the agent creates one at the start.
2. On connect and every 60 s the agent sends `AgentAdd` with its id, installation id, computer name, version and OS.
3. Every new id is **Pending** until an operator approves it on the **Agents** page. There is no automatic approval and
   no cryptographic proof of identity.

### Agent id and computer

The agent stores `MachineBinding` next to `ClientId`: the agent id and a random installation id, encrypted with DPAPI
(scope of the machine) on Windows, or with a keyed hash of the machine id on Linux. Settings copied to another computer
are recognised by it, and the agent creates a new id there. If the check is not possible, the id is kept and an error is
logged.

The server stores the installation id in `AgentEnrollment.xml` and compares it on every `AgentAdd`:

| Reported | Result |
|----------|--------|
| Same installation id | Accepted, also with a new computer name |
| Other installation id | Conflict: the record is not changed, the agent creates a new id and becomes **Pending** |
| No installation id (older agent), other computer name, registered computer connected in the last 3 minutes | Conflict: the record is not changed; the older agent has to get a new `ClientId` by hand |
| No installation id on one side, other computer name, registered computer not connected | Accepted with a warning; computer name, version and OS are not changed. **Suspend** and **Resume** accept the new name |

After a conflict the registered agent reconnects at its next `AgentAdd`, because the server sends its requests to the
computer that connected last. Agents of older versions do not do this and have to be restarted.

A cloned disk image with the same machine key and the same computer name cannot be recognised.

### Prepared settings (installers)

- Leave `ClientId` and `MachineBinding` empty.
- Create the ids of the services in `ServicesSettings.xml` during the installation. They have to be unique among all
  agents; the server logs a warning about duplicates.

## Operator UI

- **Topology** and **Agents** pages on the server GUI.
- **Agents**: list of all agents, Approve / Reject / Suspend / Resume / Revoke / Reset.
