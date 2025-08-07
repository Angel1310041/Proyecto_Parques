const terminal = document.getElementById('terminal');
const input = document.getElementById('input');
const sendBtn = document.getElementById('send');
const status = document.getElementById('status');
let polling = true;

function printToTerminal(msg, color = "#0f0") {
  const span = document.createElement('span');
  span.style.color = color;
  span.textContent = msg + "\n";
  terminal.appendChild(span);
  terminal.scrollTop = terminal.scrollHeight;
}

async function pollSerial() {
  while (polling) {
    try {
      const res = await fetch('/api/serial', { method: 'GET' });
      if (res.ok) {
        const data = await res.json();
        if (data.output && data.output.length > 0) {
          printToTerminal(data.output);
        }
        status.textContent = "Conectado";
      } else {
        status.textContent = "Error de conexión";
      }
    } catch (e) {
      status.textContent = "Desconectado";
    }
    await new Promise(r => setTimeout(r, 700));
  }
}

sendBtn.onclick = sendSerial;
input.onkeydown = function(e) {
  if (e.key === "Enter") sendSerial();
};

function sendSerial() {
  const value = input.value.trim();
  if (!value) return;
  fetch('/api/serial', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ comando: value })
  }).then(res => res.json())
    .then(data => {
      if (data.success) {
        printToTerminal("> " + value, "#fff");
      } else {
        printToTerminal("Error al enviar", "#f00");
      }
    });
  input.value = "";
}

printToTerminal("Terminal lista. Escribe un comando y presiona Enter.", "#fff");
pollSerial();
