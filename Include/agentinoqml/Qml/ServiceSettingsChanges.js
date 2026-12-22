.pragma library

// The changes of the settings of the page "Service Settings" (ServiceEditor.qml): only the changed parameters are
// sent to the agent. A parameter that is not sent keeps the value of the settings file, also when another program
// (the service, an administrator, another user) changed it after the page was opened. The agent and the
// configurator apply the parameters given and leave the others (see Docs/ServiceSettingsIntegration_Ru.md).
//
// The settings are the JSON of a ParamsSet: {"parameters": [{"id", "typeId", "data", ...}]}, the data of a
// parameter is JSON in a string, of a group a ParamsSet again. A changed parameter is sent with all of its data
// (some editors need all of it, e.g. the schedule of the backup), a group with its changed parameters only.


// The data of a parameter as an object, or undefined if it is not JSON
function parseData(parameter){
	if (!parameter || typeof parameter.data !== "string"){
		return undefined
	}

	try {
		return JSON.parse(parameter.data)
	}
	catch (error){
		return undefined
	}
}


function isParamsSet(parameter, data){
	return data !== null && typeof data === "object" && Array.isArray(data.parameters)
				&& (parameter.typeId === "ParamsSet" || data.__typename === "ParamsSet")
}


// The same data regardless of the order of the keys: the settings of the agent and those of the GUI are written
// by different code
function isSameData(first, second){
	if (first === second){
		return true
	}

	if (first === null || second === null || typeof first !== "object" || typeof second !== "object"){
		return false
	}

	if (Array.isArray(first) !== Array.isArray(second)){
		return false
	}

	if (Array.isArray(first)){
		if (first.length !== second.length){
			return false
		}

		for (let index = 0; index < first.length; ++index){
			if (!isSameData(first[index], second[index])){
				return false
			}
		}

		return true
	}

	let firstKeys = Object.keys(first)
	let secondKeys = Object.keys(second)
	if (firstKeys.length !== secondKeys.length){
		return false
	}

	for (let index = 0; index < firstKeys.length; ++index){
		let key = firstKeys[index]
		if (!Object.prototype.hasOwnProperty.call(second, key) || !isSameData(first[key], second[key])){
			return false
		}
	}

	return true
}


function findParameter(parameters, id){
	for (let index = 0; index < parameters.length; ++index){
		if (parameters[index] && parameters[index].id === id){
			return parameters[index]
		}
	}

	return null
}


function copyObject(object){
	let copy = {}
	let keys = Object.keys(object)
	for (let index = 0; index < keys.length; ++index){
		copy[keys[index]] = object[keys[index]]
	}

	return copy
}


// The ParamsSet with the changed parameters of current only, and their number (a group counts its parameters)
function changedParamsSet(base, current){
	let result = copyObject(current)
	result.parameters = []
	let count = 0

	let baseParameters = base && Array.isArray(base.parameters) ? base.parameters : []
	for (let index = 0; index < current.parameters.length; ++index){
		let parameter = current.parameters[index]
		if (!parameter || parameter.id === undefined){
			continue
		}

		let baseParameter = findParameter(baseParameters, parameter.id)
		let data = parseData(parameter)
		let baseData = parseData(baseParameter)

		if (baseParameter && isParamsSet(parameter, data) && isParamsSet(baseParameter, baseData)){
			let group = changedParamsSet(baseData, data)
			if (group.count > 0){
				let changedGroup = copyObject(parameter)
				changedGroup.data = JSON.stringify(group.paramsSet)
				result.parameters.push(changedGroup)
				count += group.count
			}

			continue
		}

		// New, changed or not readable: sent as it is
		if (!baseParameter || data === undefined || baseData === undefined || !isSameData(data, baseData)){
			result.parameters.push(parameter)
			count += 1
		}
	}

	return {"paramsSet": result, "count": count}
}


/**
	The changes of currentJson to baseJson (the settings the GUI was created with or saved last).
	Returns {"settings": JSON of a ParamsSet with the changed parameters, "count": their number}. If one of them is
	not a ParamsSet, the settings are all of currentJson (count -1): they are saved as before.
*/
function getChanges(baseJson, currentJson){
	let current
	try {
		current = JSON.parse(currentJson)
	}
	catch (error){
		return {"settings": currentJson, "count": -1}
	}

	let base
	try {
		base = JSON.parse(baseJson)
	}
	catch (error){
		base = null
	}

	if (!current || !Array.isArray(current.parameters) || !base || !Array.isArray(base.parameters)){
		return {"settings": currentJson, "count": -1}
	}

	let changes = changedParamsSet(base, current)

	return {"settings": JSON.stringify(changes.paramsSet), "count": changes.count}
}
