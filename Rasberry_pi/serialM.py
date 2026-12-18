import serial
import time


# Opens the serial connection to the ESP32 using the same baud rate as MotorTest.c
esp32 = serial.Serial(
    '/dev/ttyUSB0',
    115200,
    timeout=1
)

# Wait for the ESP32 serial connection to establish
time.sleep(2)


# Sends a test command to MotorTest.c and checks for a response
def send_command(command):
    print(f"Sending: {command}")

    esp32.write((command + '\n').encode())

    # Allow up to 2 seconds to receive a command response
    end_time = time.time() + 2

    while time.time() < end_time:
        response = esp32.readline().decode(errors='ignore').strip()

        if response:
            print("Received:", response)

        if response == "PONG" or response.startswith(("OK", "ERR")):
            return

    print("No command response received")


# Test roaming repeatedly with a half-second delay after each command
try:
    send_command("PING")
    time.sleep(1)

    send_command("PWM:75,85")
    time.sleep(1)

    send_command("PWM:85,85")
    time.sleep(1)

    send_command("PWM:85,45")
    time.sleep(1)

    send_command("PWM:120,50")
    time.sleep(1)

    send_command("PWM:abc,85")
    time.sleep(1)

except KeyboardInterrupt:
    print("Stopping test")

# Stop the robot and close serial when the test ends
finally:
    send_command("STOP")
    esp32.close()