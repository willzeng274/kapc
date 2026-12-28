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

async function write(field, text) {
  await goTo(field);
  form.querySelector(".now")?.classList.remove("now");
  field.classList.add("now");
  field.value = "";
  for (const letter of text) {
    await pause(70);
    field.value += letter;
    draw();
  }
  field.classList.remove("now");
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
    await write(fromField, from);
    await write(toField, to);
    await write(dayField, day);
    await goTo(seat, 0.5);
    seat.checked = true;
    await goTo(search, 0.5);
    find("[data-found]").textContent = "Searching …";
    await pause(1100);
    find("[data-found]").textContent = found;
    await pause(4200);
    form.reset();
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
  document.activeElement?.blur();
  bringToFront(letter);
  set("works");
  next.textContent = "And on it goes.";
});
find("[data-pause]").addEventListener("click", () => set(state === "paused" ? "works" : "paused"));
form.addEventListener("input", draw);
form.addEventListener("submit", (event) => event.preventDefault());

new IntersectionObserver(([entry]) => {
  isSeen = entry.isIntersecting;
  changed();
}).observe(desk);

bringToFront(letter);
set("works");
work();
