// The laptop shows the same desktop as the monitor. Only the laptop takes input.
const here = document.querySelector("[data-here]");
const there = document.querySelector("[data-there]");
const note = here.querySelector("textarea");
const copy = there.querySelector(".note p");
const send = document.querySelector("[data-send]");
const feedback = document.querySelector("[data-feedback]");
const motion = matchMedia("(prefers-reduced-motion: reduce)");
const delay = (change) => setTimeout(change, motion.matches ? 0 : 40);

function both(change) {
  change(here);
  delay(() => change(there));
}

function point(x, y) {
  both((screen) => {
    screen.style.setProperty("--x", x * 100 + "%");
    screen.style.setProperty("--y", y * 100 + "%");
  });
}

function write() {
  const text = note.value;
  delay(() => {
    copy.textContent = text;
    copy.scrollTop = note.scrollTop * there.clientWidth / here.clientWidth;
  });
}

let editing = false;
function takeOver() {
  editing = true;
}

for (const event of ["pointermove", "pointerdown"]) {
  here.addEventListener(event, (e) => {
    takeOver();
    const at = here.getBoundingClientRect();
    point((e.clientX - at.left) / at.width, (e.clientY - at.top) / at.height);
    here.classList.add("tracking");
  });
}
here.addEventListener("pointerleave", () => here.classList.remove("tracking"));
here.addEventListener("focusin", takeOver);
note.addEventListener("input", write);
note.addEventListener("scroll", write);

// A short struck bell. Sound only starts on a visitor's explicit request.
let audio;
let ringing;
const play = here.querySelector("[data-play]");
function playing(on) {
  both((screen) => {
    screen.classList.toggle("plays", on);
    screen.querySelector(".audio :is(button, em)").textContent = on ? "Stop" : "Play";
  });
}

function stop() {
  if (!ringing) return;
  clearTimeout(ringing.timer);
  ringing.output.disconnect();
  ringing = null;
  playing(false);
}

play.addEventListener("click", async () => {
  if (ringing) return stop();
  try {
    audio ??= new AudioContext();
    await audio.resume();
    if (ringing) return;
    const output = audio.createGain();
    output.connect(audio.destination);
    for (const offset of [0, 1.25]) {
      const start = audio.currentTime + offset;
      for (const [frequency, volume, decay] of [[670, 0.1, 2], [1318, 0.04, 1.6], [1801, 0.025, 0.9], [2726, 0.016, 0.38]]) {
        const tone = audio.createOscillator();
        const envelope = audio.createGain();
        tone.frequency.value = frequency;
        envelope.gain.setValueAtTime(0, start);
        envelope.gain.linearRampToValueAtTime(volume, start + 0.004);
        envelope.gain.exponentialRampToValueAtTime(0.00001, start + decay);
        tone.connect(envelope).connect(output);
        tone.start(start);
        tone.stop(start + decay);
      }
    }
    ringing = { output, timer: setTimeout(stop, 3300) };
    playing(true);
  } catch {
    feedback.textContent = "This browser couldn’t play the bell.";
  }
});

const save = here.querySelector("[data-save]");
const decline = here.querySelector("[data-decline]");
send.addEventListener("click", () => {
  takeOver();
  both((screen) => {
    screen.querySelector(".photo").hidden = true;
    screen.querySelector(".file").hidden = false;
  });
  note.inert = play.inert = true;
  feedback.textContent = "Choose Save or Decline in the Mac mini window.";
  send.disabled = true;
  decline.focus({ preventScroll: true });
});

function answer(accepted) {
  both((screen) => {
    screen.querySelector(".file").hidden = true;
    screen.querySelector(".photo").hidden = !accepted;
  });
  feedback.textContent = accepted ? "The Mac mini received finish.jpg." : "The Mac mini declined the file.";
  note.inert = play.inert = false;
  send.disabled = false;
  send.focus({ preventScroll: true });
}
save.addEventListener("click", () => answer(true));
decline.addEventListener("click", () => answer(false));

const sleep = (time) => new Promise((done) => setTimeout(done, time));
const notes = "Blue caps pull\nahead at the bend.";
async function show() {
  for (let step = 0; step <= 36 && !editing && !motion.matches; step++) {
    const part = 1 - (1 - step / 36) ** 3;
    point(0.82 - 0.45 * part, 0.55 - 0.12 * part);
    await sleep(22);
  }
  for (const letter of notes) {
    if (editing || motion.matches) return;
    note.value += letter;
    write();
    await sleep(65);
  }
}

point(0.82, 0.55);
if (motion.matches) {
  note.value = notes;
  write();
} else {
  new IntersectionObserver(([entry], observer) => {
    if (!entry.isIntersecting) return;
    observer.disconnect();
    show();
  }, { threshold: 0.5 }).observe(here);
}
