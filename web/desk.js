// The two windows share a desktop. Only the flight search belongs to Kap.
const desk = document.querySelector(".desk");
const find = (selector) => desk.querySelector(selector);
const pointer = find(".pointer");
const flights = find("[data-kaps]");
const draft = find(".letter");
const form = find("form");
const { from, to, day, direct, search } = form.elements;
const result = find("[data-found]");
const next = document.querySelector("[data-next]");
const log = document.querySelector("[data-log]");
const motion = matchMedia("(prefers-reduced-motion: reduce)");
const target = { device: "Laptop", window: 7 };
const pause = find("[data-pause]");
const back = find("[data-back]");
const trips = [
  ["Toronto", "Halifax", "June 12", "3 non-stop flights"],
  ["Calgary", "Victoria", "July 10", "2 non-stop flights"],
  ["Montréal", "Ottawa", "August 21", "4 non-stop flights"],
];
let trip = 0;
let visible = false;
let state = motion.matches ? "ready" : "working";
let wake;

function put(kind, text) {
  const atEnd = log.scrollTop + log.clientHeight >= log.scrollHeight - 40;
  const line = document.createElement(kind);
  line.textContent = text;
  log.append(line);
  if (atEnd && !log.matches(":focus")) log.scrollTop = log.scrollHeight;
  return line;
}

function read() {
  log.replaceChildren();
  put("b", "read " + JSON.stringify(target));
  put("span", "1 window Flight search\n 2 field Leaving from\n 3 field Flying to\n 4 field Departure date\n 5 checkbox Non-stop only\n 6 button Find flights\n");
}

function set(mode) {
  state = mode;
  desk.classList.toggle("waits", state === "waiting");
  desk.classList.toggle("running", state === "working");
  find("[data-says]").textContent = {
    ready: "Kap", working: "Kap in Flight search", waiting: "Kap waits for you",
    paused: "Kap paused", done: "Search complete",
  }[state];
  pause.textContent = { ready: "Start demo", working: "Pause", paused: "Resume", done: "Replay" }[mode] || "Pause";
  pause.hidden = state === "waiting";
  back.hidden = !pause.hidden;
  next.textContent = {
    ready: "Start the demo.",
    working: "The blue pointer is Kap.",
    waiting: "It’s yours. Press Give back, and Kap goes on.",
    paused: "Paused.",
    done: "Done. Play it again?",
  }[state];
  if (state === "waiting") {
    put("span", '\nThe person there took it over. Wait with {"wait": {"person": true}}, which ends when they are away or give it back. If they tell you to go on, use go_on.\n');
    put("b", "use " + JSON.stringify({ ...target, steps: [{ wait: { person: true } }] }));
  }
  wake?.();
}

function draw() {
  find("[data-from]").textContent = from.value.slice(0, 9);
  find("[data-to]").textContent = to.value.slice(0, 9);
}

function bringToFront(active) {
  flights.classList.toggle("front", active === flights);
  draft.classList.toggle("front", active === draft);
}

for (const event of ["pointerdown", "focusin"]) {
  draft.addEventListener(event, () => bringToFront(draft));
  flights.addEventListener(event, () => {
    bringToFront(flights);
    if (state === "working") set("waiting");
  });
}

back.addEventListener("click", () => {
  bringToFront(draft);
  set("working");
  pause.focus({ preventScroll: true });
});
pause.addEventListener("click", () => {
  if (state === "working") return set("paused");
  if (state === "done") {
    trip = (trip + 1) % trips.length;
    work();
  }
  bringToFront(draft);
  set("working");
});
motion.addEventListener("change", () => {
  if (motion.matches && state === "working") set("paused");
});

form.addEventListener("input", () => {
  draw();
  result.textContent = "";
});
form.addEventListener("submit", (event) => {
  event.preventDefault();
  const match = trips.find(([a, b, date]) => from.value === a && to.value === b && day.value === date);
  result.textContent = match && direct.checked ? match[3] : "This demo only has sample flights.";
});

async function wait(ms) {
  await new Promise((resolve) => setTimeout(resolve, ms));
  while (state !== "working" || !visible) {
    await new Promise((resolve) => (wake = resolve));
  }
}

async function work() {
  const [origin, destination, date, found] = trips[trip];
  pointer.removeAttribute("style");
  form.reset();
  draw();
  result.textContent = "";
  read();
  await wait(1200);
  const fields = [from, to, day, direct, search];
  const steps = [
    { fill: { element: 2, text: origin } },
    { fill: { element: 3, text: destination } },
    { fill: { element: 4, text: date } },
    { click: { element: 5 } },
    { click: { element: 6 } },
  ];
  const call = put("b", `use ${JSON.stringify(target).slice(0, -1)}, "steps": [\n`);
  const lines = steps.map((step, i) => {
    const line = document.createElement("i");
    line.textContent = JSON.stringify(step);
    call.append("  ", line, i === steps.length - 1 ? "\n]}" : ",\n");
    return line;
  });
  for (const [i, field] of fields.entries()) {
    lines[i].classList.add("now");
    const rect = field.getBoundingClientRect();
    const area = desk.getBoundingClientRect();
    const x = rect.left - area.left + rect.width * 0.5;
    const y = rect.top - area.top + rect.height * 0.55;
    pointer.style.transform = `translate(${x}px, ${y}px)`;
    await wait(1050);
    if (steps[i].fill) {
      field.classList.add("now");
      field.value = steps[i].fill.text;
      draw();
      await wait(650);
      field.classList.remove("now");
    } else if (field === direct) {
      direct.checked = true;
    } else {
      result.textContent = "Checking sample flights…";
      await wait(850);
      result.textContent = from.value === origin && to.value === destination && day.value === date && direct.checked
        ? found : "This demo only has sample flights.";
    }
    lines[i].classList.remove("now");
  }
  put("span", `~ 2 field Leaving from = ${from.value}\n~ 3 field Flying to = ${to.value}\n~ 4 field Departure date = ${day.value}\n~ 5 checkbox Non-stop only${direct.checked ? " (selected)" : ""}\n+ 7 text ${result.textContent}`);
  set("done");
}

new IntersectionObserver(([entry]) => {
  visible = entry.isIntersecting;
  wake?.();
}, { threshold: 0.2 }).observe(desk);

bringToFront(draft);
set(state);
work();
