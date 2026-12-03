// Update page (UpdatePage.qml) - the service types installed on the agents with the number of agents
// using each of them, filtered by the operating system of the agents. Which services and operating
// systems exist depends on the agents running against this instance, so the rows are checked
// structurally (from the GraphQL responses), not against a screenshot.

const { test, expect, gui } = require('../fixtures/test');
const { UpdatePage } = require('../pages');
const { refuse } = require('../fixtures/refuse');

// ServiceUpdatesList items as {name: agentCount}, after checking the invariants of every row.
function agentCounts(items) {
  const names = items.map((item) => item.name);
  expect(new Set(names).size, 'every service type is listed once').toBe(names.length);
  const counts = {};
  for (const item of items) {
    expect(item.name, 'a row names its service type').toBeTruthy();
    expect(item.agentCount, `"${item.name}" is used by at least one agent`).toBeGreaterThan(0);
    expect(item.latestVersion || '', 'the latest version is not provided yet').toBe('');
    expect(item.autoUpdate || false, 'auto-update is not provided yet').toBe(false);
    counts[item.name] = item.agentCount;
  }
  return counts;
}

test.describe('Update', () => {
  test.beforeEach(async ({ page }) => {
    await new UpdatePage(page).reload();
  });

  test('lists the service types with their agent counts', async ({ page }) => {
    const update = new UpdatePage(page);
    if (!(await update.isAvailable())) refuse('the Update page is not in the menu');

    const servicesSpy = gui.graphql.spyOn(page, 'ServiceUpdatesList');
    const osSpy = gui.graphql.spyOn(page, 'AgentOperatingSystemsList');
    await update.open();
    const services = await servicesSpy.wait();
    expect(services.errors, 'ServiceUpdatesList must succeed').toBeFalsy();
    const operatingSystems = await osSpy.wait();
    expect(operatingSystems.errors, 'AgentOperatingSystemsList must succeed').toBeFalsy();
    await update.expectOpen();

    agentCounts(services.data.ServiceUpdatesList.items);
    const names = operatingSystems.data.AgentOperatingSystemsList.names || [];
    expect(new Set(names).size, 'every operating system family is listed once').toBe(names.length);
    const families = ['Windows', 'Linux', 'macOS', 'Other'];
    expect(names.every((name) => families.includes(name)), `operating systems are grouped into families: ${names}`).toBe(true);
    expect(names, 'families are listed as Windows, Linux, macOS, Other').toEqual(families.filter((f) => names.includes(f)));
  });

  test('the first operating system is selected, selecting another one filters the table', async ({ page }) => {
    const update = new UpdatePage(page);
    if (!(await update.isAvailable())) refuse('the Update page is not in the menu');

    // The services are requested once the operating systems are known: of the first item of the panel.
    const firstSpy = gui.graphql.spyOn(page, 'ServiceUpdatesList');
    const osSpy = gui.graphql.spyOn(page, 'AgentOperatingSystemsList');
    await update.open();
    const operatingSystems = (await osSpy.wait()).data.AgentOperatingSystemsList;
    const first = await firstSpy.wait();
    expect(first.errors, 'the ServiceUpdatesList of the first operating system must succeed').toBeFalsy();
    const firstCounts = agentCounts(first.data.ServiceUpdatesList.items);
    await update.expectOpen();
    expect(await update.countAllOperatingSystemsItems(), 'the panel has no "All" item').toBe(0);

    const names = operatingSystems.names || [];
    test.skip(names.length === 0 || !operatingSystems.hasUnknown,
      'the panel needs an operating system family and "Unknown" to switch between them');

    const unknownSpy = gui.graphql.spyOn(page, 'ServiceUpdatesList');
    await update.selectUnknownOperatingSystem();
    const unknown = await unknownSpy.wait();
    expect(unknown.errors, 'the ServiceUpdatesList of "Unknown" must succeed').toBeFalsy();
    agentCounts(unknown.data.ServiceUpdatesList.items);

    const backSpy = gui.graphql.spyOn(page, 'ServiceUpdatesList');
    await update.selectFirstOperatingSystem();
    expect(agentCounts((await backSpy.wait()).data.ServiceUpdatesList.items),
      `${names[0]} shows the same services again`).toEqual(firstCounts);
  });

  test('a double click on a service opens its versions page', async ({ page }) => {
    const update = new UpdatePage(page);
    if (!(await update.isAvailable())) refuse('the Update page is not in the menu');

    const servicesSpy = gui.graphql.spyOn(page, 'ServiceUpdatesList');
    const osSpy = gui.graphql.spyOn(page, 'AgentOperatingSystemsList');
    await update.open();
    const names = (await osSpy.wait()).data.AgentOperatingSystemsList.names || [];
    const services = (await servicesSpy.wait()).data.ServiceUpdatesList.items;
    test.skip(services.length === 0, 'no agent of the first operating system has a service');

    const versionsSpy = gui.graphql.spyOn(page, 'ServiceVersionsList');
    await update.openFirstServiceVersions();
    const versions = await versionsSpy.wait();
    expect(versions.errors, 'ServiceVersionsList must succeed').toBeFalsy();
    await update.expectVersionsOpen();

    // Nothing is selected yet. The first item of the panel is a family if any agent reported one
    // (Set service folder is offered), otherwise "Unknown": the versions of every family are listed,
    // none can be added and no service folder can be set.
    const family = names.length > 0;
    expect(await update.commands.isAvailable('SetServiceFolder'), 'Set service folder needs an operating system').toBe(family);
    if (!family) {
      expect(await update.commands.isAvailable('Add'), 'Add needs an operating system').toBe(false);
    }
    expect(await update.commands.isAvailable('Remove'), 'Remove needs a selected version').toBe(false);
    expect(await update.commands.isAvailable('Install'), 'Install needs a selected version').toBe(false);
  });

  test('the versions page of an operating system offers Set service folder, and Add once it is set', async ({ page }) => {
    const update = new UpdatePage(page);
    if (!(await update.isAvailable())) refuse('the Update page is not in the menu');

    // The first family of the panel is selected when the page opens.
    const osSpy = gui.graphql.spyOn(page, 'AgentOperatingSystemsList');
    const servicesSpy = gui.graphql.spyOn(page, 'ServiceUpdatesList');
    await update.open();
    const names = (await osSpy.wait()).data.AgentOperatingSystemsList.names || [];
    const services = (await servicesSpy.wait()).data.ServiceUpdatesList.items;
    test.skip(names.length === 0, 'no agent of this instance reported its operating system');
    test.skip(services.length === 0, `no agent of ${names[0]} has a service`);

    // The versions of the selected family only: the request names it.
    const versionsSpy = gui.graphql.spyOn(page, 'ServiceVersionsList');
    const folderSpy = gui.graphql.spyOn(page, 'GetServiceVersionFolder');
    await update.openFirstServiceVersions();
    const versions = await versionsSpy.wait();
    expect(versions.errors, 'ServiceVersionsList must succeed').toBeFalsy();
    for (const item of versions.data.ServiceVersionsList.items) {
      expect(item.operatingSystem, `"${item.version}" is a version of ${names[0]}`).toBe(names[0]);
    }
    const folder = await folderSpy.wait();
    expect(folder.errors, 'GetServiceVersionFolder must succeed').toBeFalsy();
    await update.expectVersionsOpen();

    expect(await update.commands.isAvailable('SetServiceFolder'), 'Set service folder is offered for an operating system').toBe(true);
    const folderSet = !!folder.data.GetServiceVersionFolder.path;
    expect(await update.commands.isAvailable('Add'), 'Add is offered once the service folder is set').toBe(folderSet);
  });
});
