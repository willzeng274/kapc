// Two computers. What someone does on the left screen happens on the right one a moment later, as
// it would over a network. Until someone touches it, it shows itself.
const DELAY = 40;
const WORDS = "milk\neggs\ncall mum back";
const here = document.querySelector("[data-here]");
const there = document.querySelector("[data-there]");
const note = here.querySelector("textarea");
const hears = document.querySelector("[data-hears]");
const isStill = matchMedia("(prefers-reduced-motion: reduce)").matches;
let isTheirs = false; // The visitor's.

const both = (change) => {
  change(here);
  setTimeout(() => change(there), DELAY);
};

function point(x, y) {
  both((screen) => {
    screen.style.setProperty("--x", `${x * screen.clientWidth}px`);
    screen.style.setProperty("--y", `${y * screen.clientHeight}px`);
  });
}

function follow(event) {
  const at = here.getBoundingClientRect();
  point((event.clientX - at.left) / at.width, (event.clientY - at.top) / at.height);
}

const caret = document.createElement("i");
caret.className = "caret";

// The text, and where the visitor writes in it.
function write() {
  const text = note.value;
  const at = note.selectionEnd;
  const isWriting = document.activeElement === note;
  setTimeout(() => {
    const page = there.querySelector(".note p");
    if (isWriting) page.replaceChildren(text.slice(0, at), caret, text.slice(at));
    else page.textContent = text;
  }, DELAY);
}

here.addEventListener("pointermove", (event) => {
  isTheirs = true;
  follow(event);
});
here.addEventListener("pointerdown", (event) => {
  isTheirs = true;
  follow(event);
});
note.addEventListener("focus", () => (isTheirs = true));
for (const event of ["input", "focus", "blur", "selectionchange"]) note.addEventListener(event, write);

here.querySelector("[data-play]").addEventListener("click", () => {
  const plays = !here.classList.contains("plays");
  both((screen) => {
    screen.classList.toggle("plays", plays);
    screen.querySelector(".music :is(button, em)").textContent = plays ? "Pause" : "Play";
  });
  hears.textContent = plays ? "It plays there, and you hear it here" : "Mac mini in the living room";
});

document.querySelector("[data-send]").addEventListener("click", ({ currentTarget: button }) => {
  both((screen) => (screen.querySelector(".photo").hidden = false));
  button.textContent = "Sent";
  button.disabled = true;
});

const sleep = (time) => new Promise((done) => setTimeout(done, time));

async function show() {
  for (let step = 0; step <= 40 && !isTheirs; step++) {
    const part = 1 - (1 - step / 40) ** 3;
    point(0.85 - 0.55 * part, 0.8 - 0.42 * part);
    await sleep(22);
  }
  for (const letter of WORDS) {
    if (isTheirs) return;
    note.value += letter;
    write();
    await sleep(85);
  }
}

point(0.85, 0.8);
if (isStill) {
  note.value = WORDS;
  write();
} else {
  new IntersectionObserver(([entry], observer) => {
    if (!entry.isIntersecting) return;
    observer.disconnect();
    show();
  }, { threshold: 0.5 }).observe(here);
}
