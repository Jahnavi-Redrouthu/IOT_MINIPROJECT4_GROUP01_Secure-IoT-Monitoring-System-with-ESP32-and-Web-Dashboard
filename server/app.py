from flask import Flask, render_template, request, jsonify, session, redirect, flash
from flask_bcrypt import Bcrypt
from flask_sqlalchemy import SQLAlchemy
from Crypto.Cipher import AES
import base64, json, datetime, os, requests
from functools import lru_cache

# WeatherAPI config
WEATHER_API_KEY = os.environ.get("WEATHERAPI_KEY") or os.environ.get("WEATHER_API_KEY") or "1415b2e095784ed7990201120250511"
WEATHER_API_URL = "http://api.weatherapi.com/v1/current.json"
CACHE_DURATION = 600  # seconds (10 minutes)

# simple in-memory cache
_last_weather = None
_last_weather_time = None

# Flask & DB Setup
app = Flask(__name__)
app.secret_key = "supersecretkey"
app.config["SQLALCHEMY_DATABASE_URI"] = "sqlite:///database.db"
app.config["SQLALCHEMY_TRACK_MODIFICATIONS"] = False

db = SQLAlchemy(app)
bcrypt = Bcrypt(app)

# AES Key (Must match ESP32)
key = bytes([
    0x00, 0x01, 0x02, 0x03,
    0x04, 0x05, 0x06, 0x07,
    0x08, 0x09, 0x0A, 0x0B,
    0x0C, 0x0D, 0x0E, 0x0F
])

# Database Models
class User(db.Model):
    id = db.Column(db.Integer, primary_key=True)
    username = db.Column(db.String(50), unique=True, nullable=False)
    password = db.Column(db.String(200), nullable=False)

class SensorData(db.Model):
    id = db.Column(db.Integer, primary_key=True)
    temperature = db.Column(db.String(200))
    humidity = db.Column(db.String(200))
    timestamp = db.Column(db.DateTime, default=datetime.datetime.utcnow)

# Utility Functions
def unpad_pkcs7(data: bytes) -> bytes:
    pad_len = data[-1]
    return data[:-pad_len]

@app.before_first_request
def setup():
    db.create_all()
    # ✅ Create default admin user if not exists
    if not User.query.filter_by(username="admin").first():
        hashed_pw = bcrypt.generate_password_hash("admin123").decode("utf-8")
        db.session.add(User(username="admin", password=hashed_pw))
        db.session.commit()

# AUTHENTICATION ROUTES
@app.route("/")
def login_page():
    return render_template("login.html")

@app.route("/login", methods=["POST"])
def login():
    username = request.form["username"]
    password = request.form["password"]
    user = User.query.filter_by(username=username).first()
    if user and bcrypt.check_password_hash(user.password, password):
        session["user"] = username
        flash("Login successful!", "success")
        return redirect("/dashboard")
    flash("Invalid credentials! Try again.", "danger")
    return redirect("/")

@app.route("/logout")
def logout():
    session.pop("user", None)
    flash("You have been logged out.", "info")
    return redirect("/")

# DASHBOARD & DATA ROUTES
@app.route("/dashboard")
def dashboard():
    if "user" not in session:
        flash("Please log in first.", "warning")
        return redirect("/")
    return render_template("dashboard.html", username=session["user"])

@app.route("/upload", methods=["POST"])
def upload():
    try:
        payload = request.get_json()
        iv_b64 = payload.get("iv")
        ct_b64 = payload.get("ciphertext")
        iv = base64.b64decode(iv_b64)
        ciphertext = base64.b64decode(ct_b64)
        cipher = AES.new(key, AES.MODE_CBC, iv)
        decrypted = cipher.decrypt(ciphertext)
        decrypted = unpad_pkcs7(decrypted).decode("utf-8", errors="ignore")
        data_json = json.loads(decrypted)

        temp = str(data_json.get("temperature"))
        hum = str(data_json.get("humidity"))

        # Encrypt for storage
        enc_temp = base64.b64encode(temp.encode()).decode()
        enc_hum = base64.b64encode(hum.encode()).decode()

        entry = SensorData(temperature=enc_temp, humidity=enc_hum)
        db.session.add(entry)
        db.session.commit()

        print(f"✅ Received -> Temp: {temp}°C | Humidity: {hum}%")
        return jsonify({"message": "Data stored successfully"}), 200

    except Exception as e:
        print("⚠️ Upload error:", e)
        return jsonify({"error": str(e)}), 500

@app.route("/data")
def get_data():
    if "user" not in session:
        return redirect("/")
    records = SensorData.query.order_by(SensorData.timestamp.desc()).limit(50).all()
    result = []
    for r in records:
        result.append({
            "temp": base64.b64decode(r.temperature).decode(),
            "hum": base64.b64decode(r.humidity).decode(),
            "time": r.timestamp.strftime("%H:%M:%S")
        })
    return jsonify(result)

@app.route("/search")
def search():
    if "user" not in session:
        return redirect("/")
    threshold = float(request.args.get("threshold", 0))
    condition = request.args.get("condition", "above")
    results = []
    for r in SensorData.query.all():
        temp = float(base64.b64decode(r.temperature).decode())
        if (condition == "above" and temp > threshold) or (condition == "below" and temp < threshold):
            results.append({
                "temp": temp,
                "time": r.timestamp.strftime("%H:%M:%S")
            })
    return jsonify(results)

# Weather API
def get_weather_for_location(q="Kansas City, US"):
    """ Get weather from WeatherAPI with simple caching (10 minutes). """
    global _last_weather, _last_weather_time
    now = datetime.datetime.utcnow().timestamp()

    if _last_weather and (_last_weather_time is not None) and (now - _last_weather_time < CACHE_DURATION):
        if _last_weather.get("q") == q:
            return _last_weather.get("data")

    params = {"key": WEATHER_API_KEY, "q": q}
    resp = requests.get(WEATHER_API_URL, params=params, timeout=10)
    resp.raise_for_status()
    data = resp.json()
    result = {
        "location": f"{data['location']['name']}, {data['location']['country']}",
        "temp_c": data["current"]["temp_c"],
        "humidity": data["current"]["humidity"],
        "condition": data["current"]["condition"]["text"],
        "icon": data["current"]["condition"]["icon"].startswith("http") and data["current"]["condition"]["icon"] or f"http:{data['current']['condition']['icon']}",
        "updated": data["current"]["last_updated"]
    }

    _last_weather = {"q": q, "data": result}
    _last_weather_time = now
    return result

@app.route("/api/weather")
def weather_proxy():
    if "user" not in session:
        return jsonify({"error": "Unauthorized"}), 401
    q = request.args.get("q", default="Kansas City, US")
    try:
        weather = get_weather_for_location(q)
        return jsonify(weather)
    except requests.HTTPError as e:
        return jsonify({"error": f"Weather API HTTP error: {str(e)}"}), 502
    except Exception as e:
        return jsonify({"error": str(e)}), 500

# RUN SERVER
if __name__ == "__main__":
    with app.app_context():
        db.create_all()
        if not User.query.filter_by(username="admin").first():
            hashed_pw = bcrypt.generate_password_hash("admin123").decode("utf-8")
            db.session.add(User(username="admin", password=hashed_pw))
            db.session.commit()
            print("✅ Default admin user created in database.db")
        else:
            print("ℹ️ Admin user already exists.")

    app.run(host="0.0.0.0", port=5001, debug=True)
