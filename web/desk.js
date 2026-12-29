// The small desktop. Kap fills in a form behind the letter, and stops as soon as someone touches
// its window, as the real one does.
const desk = document.querySelector(".desk");
const find = (what) => desk.querySelector(what);
const pointer = find(".pointer");
const kaps = find("[data-kaps]");
const letter = find(".letter");
const form = find("form");
const next = document.querySelector("[data-next]");

const trips = [
  ["Toronto", "Athens", "May 7", "3 flights, one without a stop"],
  ["Zürich", "Lisbon", "June 2", "8 flights, the first at 7:10"],
  ["Montréal", "Kyoto", "October 19", "5 flights, all with a stop"],
];

// What the agent sends and hears, in the words of the real one.
const log = document.querySelector("[data-log]");
const WINDOW = { device: "MacBook", window: 7 };

function put(kind, text) {
  const isAtEnd = log.scrollTop + log.clientHeight > log.scrollHeight - 40;
  const line = document.createElement(kind);
  line.textContent = text;
  log.append(line);
  if (isAtEnd) log.scrollTop = log.scrollHeight;
  return line;
}

const heard = (text) => put("span", `${text}\n`);

// One call with its steps. Each lights up while it happens.
function sends(steps) {
  const call = put("b", `use ${JSON.stringify(WINDOW).slice(0, -1)}, "steps": [\n`);
  const lines = steps.map((step, at) => {
    const line = document.createElement("i");
    line.textContent = JSON.stringify(step);
    call.append("  ", line, at < steps.length - 1 ? ",\n" : "\n");
    return line;
  });
  call.append("]}");
  log.scrollTop = log.scrollHeight;
  return (now) => lines.forEach((line, at) => line.classList.toggle("now", at === now));
}

let state = "works"; // or waits, for the person, or paused
let isSeen = false;
let changed = () => {};

function set(to) {
  state = to;
  desk.classList.toggle("waits", state === "waits");
  desk.classList.toggle("paused", state === "paused");
  find("[data-says]").textContent = { works: "Kap in Flights", waits: "Kap waits for you", paused: "Kap is paused" }[state];
  find("[data-pause]").hidden = state === "waits";
  find("[data-pause]").textContent = state === "paused" ? "Resume" : "Pause";
  find("[data-back]").hidden = state !== "waits";
  if (to === "waits") {
    heard("The person there took it over. Wait with {\"wait\": {\"person\": true}}");
    put("b", `use ${JSON.stringify({ ...WINDOW, steps: [{ wait: { person: true } }] })}`);
  }
  changed();
}

function bringToFront(window) {
  kaps.classList.toggle("front", window === kaps);
  letter.classList.toggle("front", window === letter);
}

const sleep = (time) => new Promise((done) => setTimeout(done, time));

// Kap only ever does something while it is its turn, and somebody looks.
async function turn() {
  while (state !== "works" || !isSeen) {
    await new Promise((done) => (changed = done));
  }
}

async function pause(time) {
  await sleep(time);
  await turn();
}

async function goTo(thing, part = 0.3) {
  await turn();
  const at = thing.getBoundingClientRect();
  const from = desk.getBoundingClientRect();
  const x = at.left - from.left + Math.min(at.width * part, 120);
  const y = at.top - from.top + at.height * 0.55;
  pointer.style.transform = `translate(${x}px, ${y}px)`;
  await pause(850);
}

// The keyboard of Kap is in one thing at a time, and stays there until it goes to the next.
function focus(thing) {
  form.querySelector(".now")?.classList.remove("now");
  thing?.classList.add("now");
}

async function write(field, text) {
  await goTo(field);
  focus(field);
  field.value = "";
  for (const letter of text) {
    await pause(70);
    field.value += letter;
    draw();
  }
}

function draw() {
  find("[data-from]").textContent = form.elements.from.value;
  find("[data-to]").textContent = form.elements.to.value;
}

async function work() {
  for (let trip = 0; ; trip = (trip + 1) % trips.length) {
    const [from, to, day, found] = trips[trip];
    const { from: fromField, to: toField, day: dayField, window: seat, search } = form.elements;
    find("[data-found]").textContent = "";
    log.textContent = "";
    put("b", `read ${JSON.stringify(WINDOW)}`);
    heard("1 window Flights\n 2 field From\n 3 field To\n 4 field Leaves\n 5 checkbox Window seat\n 6 button Search");
    await pause(1600);
    const step = sends([
      { fill: { element: 2, text: from } },
      { fill: { element: 3, text: to } },
      { fill: { element: 4, text: day } },
      { click: { element: 5 } },
      { click: { element: 6 } },
    ]);
    step(0);
    await write(fromField, from);
    step(1);
    await write(toField, to);
    step(2);
    await write(dayField, day);
    step(3);
    await goTo(seat, 0.5);
    focus(seat);
    seat.checked = true;
    step(4);
    await goTo(search, 0.5);
    focus(search);
    find("[data-found]").textContent = "Searching …";
    await pause(1100);
    find("[data-found]").textContent = found;
    step(-1);
    heard(`~2 field From = ${from}\n~3 field To = ${to}\n~4 field Leaves = ${day}\n~5 checkbox Window seat (selected)\n+7 text ${found}`);
    await pause(6000);
    form.reset();
    focus();
    draw();
  }
}

letter.addEventListener("pointerdown", () => bringToFront(letter));
letter.addEventListener("focusin", () => bringToFront(letter));
for (const event of ["pointerdown", "focusin"]) {
  kaps.addEventListener(event, () => {
    bringToFront(kaps);
    if (state === "works") {
      set("waits");
      next.textContent = "It stopped, because this is yours now. Give it back when you are done.";
    }
  });
}
find("[data-back]").addEventListener("click", () => {
  bringToFront(letter);
  set("works");
  find("[data-pause]").focus({ preventScroll: true });
  next.textContent = "And on it goes.";
});
find("[data-pause]").addEventListener("click", () => set(state === "paused" ? "works" : "paused"));
form.addEventListener("input", draw);
form.addEventListener("submit", (event) => event.preventDefault());

new IntersectionObserver(([entry]) => {
  isSeen = entry.isIntersecting;
  changed();
}).observe(desk);

// Its pointer is in its window from the start.
pointer.style.transform = `translate(${kaps.offsetLeft + kaps.offsetWidth * 0.8}px, ${kaps.offsetTop + kaps.offsetHeight * 0.8}px)`;
bringToFront(letter);
set("works");
work();
