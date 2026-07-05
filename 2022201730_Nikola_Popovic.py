import serial
import smtplib
import requests
import time
import datetime
import threading
from email.mime.text import MIMEText
from email.mime.multipart import MIMEMultipart
from collections import defaultdict

#Konfiguracija
SERIAL_PORT   = 'COM3'
BAUD_RATE     = 9600

EMAIL_SENDER   = 'nikiot2026@gmail.com'
EMAIL_PASSWORD = 'etmikivqcutqgjhs'
EMAIL_RECEIVER = 'nikolap1205@gmail.com'

TS_WRITE_KEY  = '2ATPKP0ZVTLZH83S'
TS_READ_KEY   = '2OMHMS3DKBLY5MT7'
TS_CHANNEL_ID = '3416194'

#Helper
def fmt(x):
    return f"{x:.1f}" if x is not None else "N/A"

#Stanje
daily = defaultdict(list)
last_daily_report = None
motion_email_cooldown = 0

#Serial
try:
    ser = serial.Serial(SERIAL_PORT, BAUD_RATE, timeout=1)
    time.sleep(2)
    print("Spojen na Arduino.")
except Exception as e:
    print("Serial error:", e)
    exit()

#Email
def send_email(subject, body):
    msg = MIMEMultipart()
    msg['From'] = EMAIL_SENDER
    msg['To'] = EMAIL_RECEIVER
    msg['Subject'] = subject
    msg.attach(MIMEText(body, 'plain'))

    try:
        with smtplib.SMTP_SSL('smtp.gmail.com', 465) as s:
            s.login(EMAIL_SENDER, EMAIL_PASSWORD)
            s.send_message(msg)
        print(f"Email poslan: {subject}")
    except Exception as e:
        print(f"Email greska: {e}")

#Email komande
def check_email_commands():
    import imaplib
    try:
        mail = imaplib.IMAP4_SSL('imap.gmail.com')
        mail.login(EMAIL_SENDER, EMAIL_PASSWORD)
        mail.select('inbox')

        _, msgs = mail.search(None, 'UNSEEN')

        for num in msgs[0].split():
            _, data = mail.fetch(num, '(RFC822)')
            import email as emaillib
            msg = emaillib.message_from_bytes(data[0][1])

            subject = msg['Subject'].strip().lower()
            valid = ['von','voff','pon','poff','gon','goff','lon','loff']

            if subject in valid:
                ser.write((subject + '\n').encode())
                print(f"Komanda poslata Arduinu: {subject}")

            mail.store(num, '+FLAGS', '\\Seen')

        mail.logout()
    except Exception as e:
        print(f"IMAP greska: {e}")

#ThingSpeak
def upload_thingspeak(temp, brightness, garage_count, motion_count):
    url = 'https://api.thingspeak.com/update'
    params = {
        'api_key': TS_WRITE_KEY,
        'field1': temp,
        'field2': brightness,
        'field3': garage_count,
        'field4': motion_count,
    }

    try:
        r = requests.get(url, params=params, timeout=5)
        print(f"ThingSpeak: entry #{r.text.strip()}")
    except Exception as e:
        print(f"ThingSpeak greska: {e}")

#Stats
def fetch_daily_stats_thingspeak():
    url = f'https://api.thingspeak.com/channels/{TS_CHANNEL_ID}/feeds.json'
    params = {
        'api_key': TS_READ_KEY,
        'results': 288,
    }

    try:
        r = requests.get(url, params=params, timeout=10)
        feeds = r.json().get('feeds', [])
        
        today_str = datetime.date.today().isoformat()  # "2026-06-25"
        feeds = [f for f in r.json().get('feeds', []) if f.get('created_at', '').startswith(today_str)]
          
        temps = [float(f['field1']) for f in feeds if f.get('field1')]
        brightness = [float(f['field2']) for f in feeds if f.get('field2')]
        garages = [int(float(f['field3'])) for f in feeds if f.get('field3')]
        motions = [int(float(f['field4'])) for f in feeds if f.get('field4')]

        return {
            'temp_min': min(temps) if temps else None,
            'temp_max': max(temps) if temps else None,
            'temp_avg': sum(temps)/len(temps) if temps else None,

            'bright_min': min(brightness) if brightness else None,
            'bright_max': max(brightness) if brightness else None,
            'bright_avg': sum(brightness)/len(brightness) if brightness else None,

            'garage_total': max(garages) if garages else 0,
            'motion_total': max(motions) if motions else 0,
        }

    except Exception as e:
        print(f"ThingSpeak fetch greska: {e}")
        return None

#Daily report
def send_daily_report():
    stats = fetch_daily_stats_thingspeak()
    if not stats:
        return

    today = datetime.date.today().strftime('%d.%m.%Y')

    body = f"""Dnevni izvestaj Smart Home sistema — {today}

TEMPERATURA
  Minimalna : {fmt(stats['temp_min'])} °C
  Maksimalna: {fmt(stats['temp_max'])} °C
  Prosecna : {fmt(stats['temp_avg'])} °C

OSVETLJENOST
  Minimalna : {fmt(stats['bright_min'])} %
  Maksimalna: {fmt(stats['bright_max'])} %
  Prosecna : {fmt(stats['bright_avg'])} %

GARAZA
  Ukupno otvaranja: {stats['garage_total']}

DETEKCIJA POKRETA
  Ukupno detekcija: {stats['motion_total']}
"""

    send_email(f"Smart Home — Dnevni izvestaj {today}", body)

#Loop
last_email_check = 0
EMAIL_CHECK_INTERVAL = 60

last_ts_upload = 0
TS_UPLOAD_INTERVAL = 16

last_daily_report = None



def keyboard_input():
    while True:
        cmd = input()
        cmd = cmd.strip().lower()
        valid = ['von','voff','pon','poff','gon','goff']
        if cmd in valid:
            ser.write((cmd + '\n').encode())
            print(f">> Komanda poslata: {cmd}")
        else:
            print(f">> Nepoznata komanda: {cmd}")

# Pokreni unos u posebnom threadu da ne blokira loop
t = threading.Thread(target=keyboard_input, daemon=True)
t.start()

#send_daily_report()

while True:
    now = time.time()

    try:
        line = ser.readline().decode('utf-8', errors='ignore').strip()
    except:
        line = ''

    # ── DATA ─────────────────────────────
    if line.startswith("DATA:"):
        try:
            parts = line[5:].split(',')

            temp = float(parts[0])
            brightness = float(parts[1])
            garage = int(parts[2])
            motion = int(parts[3])

            print(f"Podaci: temp={temp}°C, svetlo={brightness}%, garaza={garage}, pokret={motion}")

            if now - last_ts_upload >= TS_UPLOAD_INTERVAL:
                upload_thingspeak(temp, brightness, garage, motion)
                last_ts_upload = now

        except Exception as e:
            print(f"Parse greska: {e} | linija: {line}")

    #EVENTS
    elif line == "EVT:MOTION":
        if now - motion_email_cooldown > 300:
            send_email(
                "Smart Home — Pokret detektovan!",
                f"PIR detektovao pokret u {datetime.datetime.now().strftime('%H:%M:%S')}"
            )
            motion_email_cooldown = now

    elif line == "EVT:GARAGE_OPEN":
        send_email(
            "Smart Home — Garazna vrata otvorena",
            f"Garazna vrata otvorena u {datetime.datetime.now().strftime('%H:%M:%S')}"
        )
        
    elif line:
        if not any(line.startswith(x) for x in ["Svetlost:", "Temperatura:", "Distanca:", "Senzor", ">>"]):
            print(f"Arduino: {line}")

    #Email komande
    if now - last_email_check >= 60:
        check_email_commands()
        last_email_check = now

    #Daily report
    today = datetime.date.today()
    now_dt = datetime.datetime.now()

    if now_dt.hour == 23 and now_dt.minute == 59 and last_daily_report != today:
        send_daily_report()
        last_daily_report = today

    time.sleep(0.1)
