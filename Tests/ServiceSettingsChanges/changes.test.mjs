// Tests of Include/agentinoqml/Qml/ServiceSettingsChanges.js: the module is a QML JavaScript library, so it is read as a text and run in a vm.
// The settings are the JSON of a ParamsSet as the agent gives it (GetServiceConfigurator): groups with the data of their parameters as JSON in a string.
// node --test Tests/ServiceSettingsChanges/changes.test.mjs

import assertModule from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import { test } from 'node:test';
import { fileURLToPath } from 'node:url';

// the values of the module come from another realm of the vm: they are compared as plain data
const plain = (value) => JSON.parse(JSON.stringify(value));
const assert = {
	deepEqual: (actual, expected, message) => assertModule.deepEqual(plain(actual), plain(expected), message),
	equal: (actual, expected, message) => assertModule.equal(actual, expected, message),
};

const here = path.dirname(fileURLToPath(import.meta.url));
const source = fs.readFileSync(path.join(here, '..', '..', 'Include', 'agentinoqml', 'Qml', 'ServiceSettingsChanges.js'), 'utf8').replace(/^\.pragma library/m, '');
const C = vm.runInNewContext(`${source}\n({ getChanges, isSameData })`);

// A parameter and a group as the agent writes them
const param = (id, typeId, data) => ({ __typename: 'Parameter', id, name: id, description: '', typeId, data: JSON.stringify(data) });
const group = (id, parameters) => param(id, 'ParamsSet', { __typename: 'ParamsSet', parameters });
const text = (id, value) => param(id, 'TextParam', { __typename: 'TextParam', text: value });
const flag = (id, value) => param(id, 'EnableableParam', { __typename: 'EnableableParam', value });
const integer = (id, value, min, max) => param(id, 'ConstrainedIntegerParam', {
	__typename: 'ConstrainedIntegerParam', maxValue: { __typename: 'IntegerParam', value: max }, minValue: { __typename: 'IntegerParam', value: min }, value });
const settings = (parameters) => ({ __typename: 'ParamsSet', parameters });

function makeSettings(values = {}) {
	const v = (key, value) => (key in values ? values[key] : value);
	return settings([
		group('Database', [
			param('DatabaseAccessSettings', 'DatabaseAccessSettings', { __typename: 'DatabaseAccessSettings', dbName: 'puma', host: 'localhost', port: v('dbPort', 5432), username: 'postgres' }),
			text('DatabasePassword', v('password', '')),
		]),
		group('Backup', [
			param('SchedulerParams', 'SchedulerParam', { __typename: 'SchedulerParam', interval: v('interval', 86400), startTime: '01-01-2020 04:00' }),
		]),
		group('SmtpServer', [
			text('ServerAddress', v('smtpAddress', '')),
			integer('Port', v('smtpPort', 465), 1, 65535),
		]),
		group('Security', [
			group('SignIn', [
				flag('MfaRequiredForAll', v('mfa', false)),
				text('SystemUseNotification', v('notification', '')),
			]),
			group('PasswordPolicy', [
				integer('MinPasswordLength', v('minLength', 12), 8, 128),
				integer('PasswordHistoryDepth', v('history', 5), 0, 24),
			]),
		]),
	]);
}

// The changes as a list of the paths of the parameters sent and their data
function sentParameters(changes) {
	const out = {};
	const walk = (paramsSet, prefix) => {
		for (const parameter of paramsSet.parameters) {
			const data = JSON.parse(parameter.data);
			const id = prefix ? `${prefix}/${parameter.id}` : parameter.id;
			if (parameter.typeId === 'ParamsSet') walk(data, id);
			else out[id] = data;
		}
	};
	walk(JSON.parse(changes.settings), '');
	return out;
}

// The same JSON with the keys of every object in another order, as other code may write it
function reordered(value) {
	if (Array.isArray(value)) return value.map(reordered);
	if (value === null || typeof value !== 'object') return value;
	const out = {};
	for (const key of Object.keys(value).reverse()) {
		out[key] = key === 'data' && typeof value[key] === 'string' ? JSON.stringify(reordered(JSON.parse(value[key]))) : reordered(value[key]);
	}
	return out;
}

const json = (value) => JSON.stringify(value);

test('no change: nothing is sent', () => {
	const changes = C.getChanges(json(makeSettings()), json(makeSettings()));
	assert.equal(changes.count, 0);
	assert.deepEqual(JSON.parse(changes.settings).parameters, []);
});

test('the same settings written with the keys in another order are no change', () => {
	const changes = C.getChanges(json(makeSettings()), json(reordered(makeSettings())));
	assert.equal(changes.count, 0);
});

test('a parameter of a nested group: only it, with all of its data, in its groups', () => {
	const changes = C.getChanges(json(makeSettings()), json(makeSettings({ minLength: 16 })));
	assert.equal(changes.count, 1);
	assert.deepEqual(sentParameters(changes), {
		'Security/PasswordPolicy/MinPasswordLength': { __typename: 'ConstrainedIntegerParam', maxValue: { __typename: 'IntegerParam', value: 128 }, minValue: { __typename: 'IntegerParam', value: 8 }, value: 16 },
	});

	// the groups keep their ID, name and type
	const top = JSON.parse(changes.settings);
	assert.deepEqual(top.parameters.map((parameter) => [parameter.id, parameter.name, parameter.typeId]), [['Security', 'Security', 'ParamsSet']]);
	const security = JSON.parse(top.parameters[0].data);
	assert.deepEqual(security.__typename, 'ParamsSet');
	assert.deepEqual(security.parameters.map((parameter) => parameter.id), ['PasswordPolicy']);
});

test('changes in several groups: those parameters only', () => {
	const changes = C.getChanges(json(makeSettings()), json(reordered(makeSettings({ smtpAddress: 'smtp.example.com', mfa: true, interval: 3600, notification: 'Только для «своих» & "тест"' }))));
	assert.equal(changes.count, 4);
	assert.deepEqual(Object.keys(sentParameters(changes)).sort(), [
		'Backup/SchedulerParams', 'Security/SignIn/MfaRequiredForAll', 'Security/SignIn/SystemUseNotification', 'SmtpServer/ServerAddress']);
	// all the data of a changed parameter: the schedule needs its start time too
	assert.deepEqual(sentParameters(changes)['Backup/SchedulerParams'], { __typename: 'SchedulerParam', interval: 3600, startTime: '01-01-2020 04:00' });
	assert.deepEqual(sentParameters(changes)['Security/SignIn/SystemUseNotification'].text, 'Только для «своих» & "тест"');
});

test('a field of a composite parameter: the parameter with all of its fields', () => {
	const changes = C.getChanges(json(makeSettings()), json(makeSettings({ dbPort: 5433 })));
	assert.deepEqual(sentParameters(changes), {
		'Database/DatabaseAccessSettings': { __typename: 'DatabaseAccessSettings', dbName: 'puma', host: 'localhost', port: 5433, username: 'postgres' },
	});
});

test('a password: sent when typed, not when left empty', () => {
	assert.equal(C.getChanges(json(makeSettings()), json(makeSettings())).count, 0);
	assert.deepEqual(sentParameters(C.getChanges(json(makeSettings()), json(makeSettings({ password: 'secret' })))), {
		'Database/DatabasePassword': { __typename: 'TextParam', text: 'secret' },
	});
});

test('a value changed and changed back is no change', () => {
	const base = json(makeSettings());
	assert.equal(C.getChanges(base, json(makeSettings({ minLength: 12 }))).count, 0);
});

test('a number and a string of it are different values', () => {
	const changes = C.getChanges(json(makeSettings()), json(makeSettings({ smtpPort: '465' })));
	assert.equal(changes.count, 1);
});

test('a parameter that the base has not is sent', () => {
	const current = makeSettings();
	const smtp = JSON.parse(current.parameters[2].data);
	smtp.parameters.push(text('Username', 'user'));
	current.parameters[2] = { ...current.parameters[2], data: JSON.stringify(smtp) };
	current.parameters.push(group('Ldap', [flag('LdapEnabled', true)]));

	const changes = C.getChanges(json(makeSettings()), json(current));
	assert.deepEqual(sentParameters(changes), {
		'SmtpServer/Username': { __typename: 'TextParam', text: 'user' },
		'Ldap/LdapEnabled': { __typename: 'EnableableParam', value: true },
	});
});

test('a parameter that the current settings have not is not sent (it cannot be removed)', () => {
	const current = makeSettings();
	current.parameters.splice(1, 1);
	assert.equal(C.getChanges(json(makeSettings()), json(current)).count, 0);
});

test('a parameter whose data are not JSON is sent as it is', () => {
	const current = makeSettings();
	const smtp = JSON.parse(current.parameters[2].data);
	smtp.parameters[0] = { ...smtp.parameters[0], data: '{not json' };
	current.parameters[2] = { ...current.parameters[2], data: JSON.stringify(smtp) };

	const changes = C.getChanges(json(makeSettings()), json(current));
	assert.equal(changes.count, 1);
	const sentSmtp = JSON.parse(JSON.parse(changes.settings).parameters[0].data);
	assert.deepEqual(sentSmtp.parameters[0].data, '{not json');
});

test('a group that was a parameter (or the other way round) is sent whole', () => {
	const current = makeSettings();
	current.parameters[1] = text('Backup', 'none');
	const changes = C.getChanges(json(makeSettings()), json(current));
	assert.deepEqual(sentParameters(changes), { Backup: { __typename: 'TextParam', text: 'none' } });
});

test('without a usable base all the settings are sent, as before', () => {
	const current = json(makeSettings({ minLength: 16 }));
	for (const base of ['', '{not json', '[]', '{}', json({ parameters: 'x' })]) {
		const changes = C.getChanges(base, current);
		assert.equal(changes.count, -1, `base ${base}`);
		assert.equal(changes.settings, current, `base ${base}`);
	}
});

test('current settings that are not a ParamsSet are sent as they are', () => {
	for (const current of ['{not json', '{}', '[]']) {
		const changes = C.getChanges(json(makeSettings()), current);
		assert.equal(changes.count, -1, `current ${current}`);
		assert.equal(changes.settings, current, `current ${current}`);
	}
});

test('the other fields of the ParamsSet stay', () => {
	const current = { ...makeSettings({ mfa: true }), extra: 1 };
	const changes = C.getChanges(json(makeSettings()), json(current));
	assert.equal(JSON.parse(changes.settings).__typename, 'ParamsSet');
	assert.equal(JSON.parse(changes.settings).extra, 1);
});
