let chart;

// Initialize Chart.js chart
async function fetchData() {
  try {
    const res = await fetch('/data');
    const data = await res.json();
    const labels = data.map(d => d.time).reverse();
    const temps = data.map(d => parseFloat(d.temp)).reverse();
    const hums = data.map(d => parseFloat(d.hum)).reverse();

    if (!chart) {
      chart = new Chart(document.getElementById('tempChart'), {
        type: 'line',
        data: {
          labels,
          datasets: [
            {
              label: 'Temperature (°C)',
              data: temps,
              borderColor: 'red',
              borderWidth: 2,
              fill: false,
              tension: 0.1
            },
            {
              label: 'Humidity (%)',
              data: hums,
              borderColor: 'blue',
              borderWidth: 2,
              fill: false,
              tension: 0.1
            }
          ]
        },
        options: {
          responsive: true,
          scales: { y: { beginAtZero: true } }
        }
      });
    } else {
      chart.data.labels = labels;
      chart.data.datasets[0].data = temps;
      chart.data.datasets[1].data = hums;
      chart.update();
    }
  } catch (err) {
    console.error('Error fetching IoT data:', err);
  }
}

// Search function for threshold filter
async function search() {
  const threshold = document.getElementById('threshold').value;
  const condition = document.getElementById('condition').value;
  try {
    const res = await fetch(`/search?threshold=${threshold}&condition=${condition}`);
    const data = await res.json();
    const results = document.getElementById('results');
    results.innerHTML = '';

    if (data.length === 0) {
      results.innerHTML = '<li>No results found.</li>';
      return;
    }

    data.forEach(d => {
      const li = document.createElement('li');
      li.textContent = `Temp: ${d.temp}°C at ${d.time}`;
      results.appendChild(li);
    });
  } catch (err) {
    console.error('Search failed:', err);
  }
}

// Logout
function logout() {
  window.location.href = '/logout';
}

// Fetch weather data from Flask proxy
async function fetchWeather(q = "Kansas City") {
  try {
    const res = await fetch(`/api/weather?q=${encodeURIComponent(q)}`, {
      credentials: "include"
    });
    const data = await res.json();

    if (!res.ok || data.error) {
      console.warn("Weather fetch failed:", data.error);
      document.getElementById('weatherLocation').textContent = "Weather unavailable";
      return;
    }

    document.getElementById('weatherLocation').textContent = data.location;
    document.getElementById('weatherCondition').textContent = data.condition;
    document.getElementById('weatherTemp').textContent = data.temp_c;
    document.getElementById('weatherHumidity').textContent = data.humidity;
    document.getElementById('weatherUpdated').textContent = data.updated;
    document.getElementById('weatherIcon').src = data.icon;

  } catch (err) {
    console.error("Error fetching weather:", err);
    document.getElementById('weatherLocation').textContent = "Weather error";
  }
}

// On page load
window.addEventListener("DOMContentLoaded", () => {
  fetchData();
  setInterval(fetchData, 5000);

  fetchWeather();
  setInterval(fetchWeather, 600000); // every 10 minutes
});
