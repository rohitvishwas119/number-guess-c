let selectedMode = "medium";
let totalMin = 1, totalMax = 100;
let timerInterval = null;
let timeLeft = 45;

// Built-in Web Audio API Sound Effects (No mp3 files needed)
const audioCtx = new (window.AudioContext || window.webkitAudioContext)();
function playTone(freq, duration, type = "sine") {
    const osc = audioCtx.createOscillator();
    const gain = audioCtx.createGain();
    osc.type = type;
    osc.frequency.setValueAtTime(freq, audioCtx.currentTime);
    gain.gain.setValueAtTime(0.08, audioCtx.currentTime);
    gain.gain.exponentialRampToValueAtTime(0.001, audioCtx.currentTime + duration);
    osc.connect(gain);
    gain.connect(audioCtx.destination);
    osc.start();
    osc.stop(audioCtx.currentTime + duration);
}

// Mode Selection
document.querySelectorAll(".mode-btn").forEach(btn => {
    btn.addEventListener("click", () => {
        document.querySelectorAll(".mode-btn").forEach(b => b.classList.remove("active"));
        btn.classList.add("active");
        selectedMode = btn.dataset.mode;
        playTone(420, 0.08);
    });
});

document.getElementById("start-btn").addEventListener("click", startGame);
document.getElementById("guess-btn").addEventListener("click", submitGuess);
document.getElementById("guess-input").addEventListener("keypress", e => {
    if (e.key === "Enter") submitGuess();
});

async function startGame() {
    const name = encodeURIComponent(document.getElementById("player-name").value.trim() || "Player");
    const res = await fetch(`/api/start?mode=${selectedMode}&name=${name}`);
    const data = await res.json();

    totalMin = data.min;
    totalMax = data.max;

    document.getElementById("setup-screen").classList.add("hidden");
    document.getElementById("game-screen").classList.remove("hidden");
    document.getElementById("restart-btn").classList.add("hidden");
    document.getElementById("guess-input").disabled = false;
    document.getElementById("guess-btn").disabled = false;
    document.getElementById("guess-input").value = "";
    document.getElementById("history-pills").innerHTML = "";
    document.getElementById("hint-text").textContent = "";

    [1, 2, 3].forEach(i => document.getElementById(`hint-${i}`).disabled = false);

    document.getElementById("stat-mode").textContent = selectedMode.toUpperCase();
    document.getElementById("stat-range").textContent = `${totalMin} – ${totalMax}`;
    updateRangeBar(totalMin, totalMax);

    const fb = document.getElementById("feedback");
    fb.className = "feedback";
    fb.textContent = `Guess a number between ${totalMin} and ${totalMax}`;

    document.getElementById("heat-bar").style.width = "0%";
    document.getElementById("heat-label").textContent = "WAITING...";

    clearInterval(timerInterval);
    if (selectedMode === "time") {
        timeLeft = 45;
        document.getElementById("stat-left-label").textContent = "TIME LEFT";
        document.getElementById("stat-left").textContent = `${timeLeft}s`;
        timerInterval = setInterval(async () => {
            timeLeft--;
            document.getElementById("stat-left").textContent = `${timeLeft}s`;
            if (timeLeft <= 0) {
                clearInterval(timerInterval);
                const r = await fetch("/api/timeout");
                const tdata = await r.json();
                endGame(false, `Time's up! The number was ${tdata.secret}`);
            }
        }, 1000);
    } else {
        document.getElementById("stat-left-label").textContent = "ATTEMPTS LEFT";
        document.getElementById("stat-left").textContent = data.max_attempts;
    }

    document.getElementById("guess-input").focus();
    playTone(520, 0.12);
}

async function submitGuess() {
    const input = document.getElementById("guess-input");
    const val = parseInt(input.value);
    if (isNaN(val)) return;

    const res = await fetch(`/api/guess?val=${val}&time=${timeLeft}`);
    const data = await res.json();
    if (data.error) return;

    input.value = "";
    if (selectedMode !== "time") {
        document.getElementById("stat-left").textContent = data.left;
    }

    document.getElementById("stat-range").textContent = `${data.curr_min} – ${data.curr_max}`;
    updateRangeBar(data.curr_min, data.curr_max);
    updateHeatMeter(data.heat, data.temp);

    const pill = document.createElement("div");
    pill.className = "pill";
    const arrow = data.direction === "low" ? "↑" : data.direction === "high" ? "↓" : "✓";
    pill.textContent = `${val} ${arrow}`;
    document.getElementById("history-pills").prepend(pill);

    if (data.won) {
        clearInterval(timerInterval);
        endGame(true, `Exact Match! Score: ${data.score} pts`);
        loadLeaderboard();
    } else if (data.lost) {
        clearInterval(timerInterval);
        endGame(false, `Game Over! Secret number was ${data.secret}`);
    } else {
        const fb = document.getElementById("feedback");
        fb.textContent = data.direction === "low" ? "Too Low — Aim Higher" : "Too High — Aim Lower";
        const box = document.getElementById("guess-box");
        box.classList.remove("shake");
        void box.offsetWidth;
        box.classList.add("shake");
        playTone(220 + data.heat * 3, 0.12, "triangle");
    }
}

async function useHint(type) {
    const btn = document.getElementById(`hint-${type}`);
    btn.disabled = true;
    const res = await fetch(`/api/hint?type=${type}`);
    const data = await res.json();
    document.getElementById("hint-text").textContent = data.msg;
    document.getElementById("stat-range").textContent = `${data.curr_min} – ${data.curr_max}`;
    updateRangeBar(data.curr_min, data.curr_max);
    playTone(660, 0.1);
}

function updateRangeBar(cMin, cMax) {
    const span = totalMax - totalMin;
    const leftPct = ((cMin - totalMin) / span) * 100;
    const widthPct = Math.max(((cMax - cMin) / span) * 100, 3);
    const fill = document.getElementById("range-fill");
    fill.style.left = `${leftPct}%`;
    fill.style.width = `${widthPct}%`;
}

function updateHeatMeter(heat, temp) {
    const bar = document.getElementById("heat-bar");
    const label = document.getElementById("heat-label");
    bar.style.width = `${heat}%`;
    label.textContent = `${temp} (${heat}%)`;

    const colors = {
        FREEZING: "#3b82f6",
        COLD: "#06b6d4",
        WARM: "#f59e0b",
        HOT: "#f97316",
        BOILING: "#ef4444",
        EXACT: "#22c55e"
    };
    bar.style.backgroundColor = colors[temp] || "#38bdf8";
}

function endGame(won, msg) {
    const fb = document.getElementById("feedback");
    fb.textContent = msg;
    fb.className = `feedback ${won ? "win" : "lose"}`;
    document.getElementById("guess-input").disabled = true;
    document.getElementById("guess-btn").disabled = true;
    [1, 2, 3].forEach(i => document.getElementById(`hint-${i}`).disabled = true);
    document.getElementById("restart-btn").classList.remove("hidden");

    if (won) {
        playTone(523, 0.12);
        setTimeout(() => playTone(659, 0.12), 120);
        setTimeout(() => playTone(784, 0.25), 240);
    } else {
        playTone(180, 0.3, "sawtooth");
    }
}

function resetToMenu() {
    clearInterval(timerInterval);
    document.getElementById("game-screen").classList.add("hidden");
    document.getElementById("setup-screen").classList.remove("hidden");
}

async function loadLeaderboard() {
    const res = await fetch("/api/leaderboard");
    const list = await res.json();
    const tbody = document.getElementById("leaderboard-body");
    if (!list.length) {
        tbody.innerHTML = `<tr><td colspan="4" class="empty">No scores yet</td></tr>`;
        return;
    }
    tbody.innerHTML = list.map((item, idx) => `
        <tr>
            <td>${idx + 1}</td>
            <td>${item.name}</td>
            <td>${item.mode.toUpperCase()}</td>
            <td><strong>${item.score}</strong></td>
        </tr>
    `).join("");
}

loadLeaderboard();