// The packaged computer app shares its (demo's) farm on localhost:8080: the API (api/openapi.yaml) and,
// in a browser as large as a phone, the web page. The packaged app has a Java of its own, cut to size, and
// carries the page along, so this finds what it lacks too. The page is the app, with the test ids of
// scenarios.json as its elements' ids. When a step fails the page's picture is printed.
//   node web.mjs      (needs: npm i playwright && npx playwright install chromium; the app started
//                      with AGRIGATE_DEMO="setup=done api=on")
import { chromium } from 'playwright'

const base = 'http://localhost:8080', code = '4321', robot = '/api/machines/robot'
let failed = false
function say(ok, name, detail = '') {
  console.log(`${ok ? 'ok  ' : 'FAIL'} ${name}${ok ? '' : ': ' + detail}`)
  failed ||= !ok
}
for (let i = 0; i < 120 && !(await fetch(base + '/').then(r => r.ok, () => false)); i++) await new Promise(r => setTimeout(r, 2_000))

// ---- the API ----
async function ask(method, path, with_ = code) {
  const r = await fetch(base + path, { method, headers: with_ ? { Authorization: `Bearer ${with_}` } : {} })
  return `${r.status} ${await r.text()}`
}
async function api(name, method, path, want, with_ = code) {
  const answer = await ask(method, path, with_)
  say(want.test(answer), name, answer.slice(0, 300))
}
await api('api: not without the access code', 'GET', '/api/machines', /^401 .*"unauthorized"/, '')
await api('api: the machines', 'GET', '/api/machines', /^200 \{"machines":\[\{.*"manureRobot"/)
await api('api: the robot read now', 'POST', robot + '/refresh', /^200 .*"schedule":true/)
await api('api: nothing to stop', 'POST', robot + '/stop', /^409 .*"busy"/)
await api('api: a dry run', 'POST', robot + '/routes/A/check', /^200 .*"checked"/)
await api('api: a link in a browser starts nothing', 'GET', robot + '/routes/A/start', /^404 /)

// ---- the page ----
const browser = await chromium.launch()
const context = await browser.newContext({ viewport: { width: 390, height: 844 }, locale: 'en-GB', isMobile: true, hasTouch: true })
const page = await context.newPage()
const calls = []
page.on('pageerror', e => calls.push(`error ${e}`))
page.on('request', r => { if (r.url().includes('/api')) calls.push(`${r.method()} ${decodeURIComponent(new URL(r.url()).pathname)}`) })
const finger = await context.newCDPSession(page)
const touch = (type, at) => finger.send('Input.dispatchTouchEvent', { type, touchPoints: at ? [at] : [] })

async function step(name, what) {
  try {
    await what()
    say(true, name)
  } catch (e) {
    say(false, name, `${e} | ${calls.slice(-8).join(', ')}`)
    console.log(`     picture ${(await page.screenshot()).toString('base64')}`)
  }
}
const element = id => page.locator(`[id="${id}"]`).first()
const there = (id, text = '') => page.locator(`[id="${id}"]`, text ? { hasText: text } : {}).first().waitFor({ state: 'attached', timeout: 30_000 })
/** Of where it stays: rows move while a page fills, and a sheet slides in. */
async function middle(id) {
  await there(id)
  let b, before
  do {
    before = JSON.stringify(b)
    await page.waitForTimeout(300)
    b = await element(id).boundingBox()
  } while (JSON.stringify(b) !== before)
  return { x: b.x + b.width / 2, y: b.y + b.height / 2 }
}
async function tap(id) {
  const { x, y } = await middle(id)
  await page.touchscreen.tap(x, y)
}
async function called(what, times = 1) {
  const end = Date.now() + 10_000
  while (calls.filter(c => c === what).length < times) {
    if (Date.now() > end) throw new Error(`no ${what}`)
    await page.waitForTimeout(100)
  }
}

await step('page: the first start asks for the access code', async () => {
  await page.goto(base + '/')
  await tap('welcome-start')
  await tap('field-password')
  await page.keyboard.type(code)
  await tap('connect-test')
  await tap('connect-done')
  await there('fact-schedule', 'On')
})
await step('page: a dry run, by the app on the computer', async () => {
  await tap('route-A')
  await tap('run-dry')
  await called(`POST ${robot}/routes/A/check`)
  await there('run-result')
})
// Loading it again is what a visitor does the next day: the code is still known. Compose also needs it here:
// once a sheet has been open, its page no longer tells its elements (ComposeWebSemanticsListener, 1.12).
await step('page: opened again, it knows its code', async () => {
  await page.setViewportSize({ width: 390, height: 1200 })
  await page.reload()
  await there('fact-schedule')
})
await step('page: a key of the panel, for as long as a finger is on it', async () => {
  await tap('screen-panel')
  await tap('panel-connect')
  await there('panel-disconnect')
  await touch('touchStart', await middle('key-down'))
  await called(`POST ${robot}/panel/down/down`, 3)
  await touch('touchEnd')
  await called(`POST ${robot}/panel/down/up`)
})
// the page closed while a finger holds a key: that key comes up, and somebody else can use the panel soon
await step('page: closed while a key is down', async () => {
  calls.length = 0
  await touch('touchStart', await middle('key-down'))
  await called(`POST ${robot}/panel/down/down`)
  await page.close()
})
const closed = Date.now()
let key
do {   // the page closes the panel too: that may just come in between
  await ask('POST', robot + '/panel/open')
  key = await ask('POST', robot + '/panel/up')
} while (!key.startsWith('200 ') && Date.now() - closed < 4_000)
say(/^200 .*"pressed"/.test(key), 'api: another key, within seconds', key)
await browser.close()
process.exit(failed ? 1 : 0)
