.pragma library

// The data of a version of a service for the versions page (ServiceVersionsView.qml) and the tab of a version
// (ServiceVersionInfoView.qml): the answers of the server as plain objects.


// The names of the agents the version is installed on, from the meta info of the version (GetElementMetaInfo
// of the collection "ServiceVersions": the parameter "Agents" holds a JSON array).
function getAgentNames(elementMetaInfo){
	let names = []
	let params = elementMetaInfo ? elementMetaInfo.m_infoParams : null
	let count = params && params.count !== undefined ? params.count : 0
	for (let i = 0; i < count; ++i){
		let param = params.get(i).item
		if (!param || String(param.m_id) !== "Agents"){
			continue
		}

		try {
			let parsed = JSON.parse(String(param.m_data))
			if (Array.isArray(parsed)){
				for (let j = 0; j < parsed.length; ++j){
					names.push(String(parsed[j]))
				}
			}
		}
		catch (error){
			console.warn("Unable to read the agents of the version:", error.message)
		}
	}

	return names
}


// The information of the version from version.info (the SDL object ServiceVersionManifest of
// GetServiceVersionManifest) as the plain object ServiceVersionManifestView.manifest expects.
function createManifest(manifestObject){
	let toReferences = function(model){
		let references = []
		let count = model && model.count !== undefined ? model.count : 0
		for (let i = 0; i < count; ++i){
			let item = model.get(i).item
			if (item && item.m_service){
				references.push({"service": String(item.m_service), "version": item.m_version ? String(item.m_version) : ""})
			}
		}

		return references
	}

	let toStrings = function(list){
		let result = []
		if (list){
			for (let i = 0; i < list.length; ++i){
				result.push(String(list[i]))
			}
		}

		return result
	}

	return {
		"archiveName": manifestObject.m_archiveName ? String(manifestObject.m_archiveName) : "",
		"fileName": manifestObject.m_fileName ? String(manifestObject.m_fileName) : "",
		"version": manifestObject.m_version ? String(manifestObject.m_version) : "",
		"releaseDate": manifestObject.m_releaseDate ? String(manifestObject.m_releaseDate) : "",
		"dataCompatible": manifestObject.m_dataCompatible ? String(manifestObject.m_dataCompatible) : "",
		"lastCompatibleVersion": manifestObject.m_lastCompatibleVersion ? String(manifestObject.m_lastCompatibleVersion) : "",
		"dependencies": toReferences(manifestObject.hasDependencies() ? manifestObject.m_dependencies : null),
		"dependents": toReferences(manifestObject.hasDependents() ? manifestObject.m_dependents : null),
		"changes": toStrings(manifestObject.m_changes),
		"warnings": toStrings(manifestObject.m_warnings)
	}
}
