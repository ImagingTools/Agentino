-- Permissions of the groups of users stored by the bare feature id ("ViewAgents") are stored by the full path of the
-- feature in the permission tree of Agentino ("/AgentinoManagement/AgentManagement/ViewAgents"): only paths
-- are permissions now. Every revision is converted, an old one can be restored. Paths and unknown ids are
-- left as they are, the ids are the nodes of Impl/AgentinoServer/AgentinoFeatures.h.
-- The permissions are kept by product: only the ones of Agentino are converted (products Agentino and
-- AgentinoServerTest, the application id of the test server).
-- json() around every inserted value: a subquery or CASE may lose the JSON subtype in some SQLite versions,
-- the value would be stored as a string then
WITH "PermissionPaths"("Id", "Path") AS (VALUES
    ('AgentinoManagement', '/AgentinoManagement'),
    ('ServiceManagement', '/AgentinoManagement/ServiceManagement'),
    ('StopService', '/AgentinoManagement/ServiceManagement/StopService'),
    ('StartService', '/AgentinoManagement/ServiceManagement/StartService'),
    ('ViewServices', '/AgentinoManagement/ServiceManagement/ViewServices'),
    ('EditService', '/AgentinoManagement/ServiceManagement/EditService'),
    ('ChangeService', '/AgentinoManagement/ServiceManagement/EditService/ChangeService'),
    ('RemoveService', '/AgentinoManagement/ServiceManagement/EditService/RemoveService'),
    ('AddService', '/AgentinoManagement/ServiceManagement/EditService/AddService'),
    ('ManageVersionRepository', '/AgentinoManagement/ServiceManagement/ManageVersionRepository'),
    ('AgentManagement', '/AgentinoManagement/AgentManagement'),
    ('EditAgent', '/AgentinoManagement/AgentManagement/EditAgent'),
    ('RemoveAgent', '/AgentinoManagement/AgentManagement/EditAgent/RemoveAgent'),
    ('AddAgent', '/AgentinoManagement/AgentManagement/EditAgent/AddAgent'),
    ('ChangeAgent', '/AgentinoManagement/AgentManagement/EditAgent/ChangeAgent'),
    ('ViewAgents', '/AgentinoManagement/AgentManagement/ViewAgents'),
    ('ApproveAgents', '/AgentinoManagement/AgentManagement/ApproveAgents'),
    ('RemoteTerminal', '/AgentinoManagement/AgentManagement/RemoteTerminal'),
    ('TopologyManagement', '/AgentinoManagement/TopologyManagement'),
    ('ViewTopology', '/AgentinoManagement/TopologyManagement/ViewTopology')
)
UPDATE "UserGroups" SET "Document" = json_replace("Document",
    '$.Permissions', json((SELECT json_group_array(json(CASE
            WHEN "product"."type" = 'object' AND json_extract("product"."value", '$.ProductId') IN ('Agentino', 'AgentinoServerTest')
                THEN json_replace("product"."value", '$.Permissions', json((SELECT json_group_array(COALESCE((SELECT "Path" FROM "PermissionPaths" WHERE "PermissionPaths"."Id" = "permission"."value"), "permission"."value")) FROM json_each("product"."value", '$.Permissions') AS "permission")))
            WHEN "product"."type" = 'object' THEN "product"."value"
            ELSE json_quote("product"."value") END))
        FROM json_each("Document", '$.Permissions') AS "product")),
    '$.Restrictions', json((SELECT json_group_array(COALESCE((SELECT "Path" FROM "PermissionPaths" WHERE "PermissionPaths"."Id" = "restriction"."value"), "restriction"."value")) FROM json_each("Document", '$.Restrictions') AS "restriction")))
WHERE EXISTS (SELECT 1 FROM "PermissionPaths" WHERE instr("Document", '"' || "PermissionPaths"."Id" || '"') > 0);
