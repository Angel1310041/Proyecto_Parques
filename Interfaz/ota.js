    const form = document.getElementById('otaForm');
    const progressBar = document.getElementById('bar');
    const progressContainer = document.getElementById('progress');
    const statusText = document.getElementById('status');

    form.onsubmit = function (e) {
    e.preventDefault(); // Evitar el envío normal del formulario

    const fileInput = form.querySelector('input[type="file"]');
    const file = fileInput.files[0];
    if (!file) {
    alert("Por favor selecciona un archivo.");
    return;
    }

    const xhr = new XMLHttpRequest();
    xhr.open("POST", "/actualizar", true);

    // Mostrar la barra de progreso
    progressContainer.style.display = "block";

    // Actualizar la barra de progreso
    xhr.upload.onprogress = function (event) {
    if (event.lengthComputable) {
    const percentComplete = (event.loaded / event.total) * 100;
    progressBar.style.width = percentComplete + "%";
    }
    };

    // Manejar la respuesta del servidor
    xhr.onload = function () {
    if (xhr.status === 200) {
    statusText.textContent = "Actualización completada con éxito. Reiniciando...";
    setTimeout(() => {
    location.reload();
    }, 3000);
    } else {
    statusText.textContent = "Error durante la actualización: " + xhr.responseText;
    }
    };

    xhr.onerror = function () {
    statusText.textContent = "Error de conexión.";
    };

    // Enviar el archivo
    const formData = new FormData();
    formData.append("firmware", file);
    xhr.send(formData);
    };