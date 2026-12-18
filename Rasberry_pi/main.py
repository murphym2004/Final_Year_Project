import cv2 # shows camera window and draws text overlay on video feed
import cvzone # helps to draw bounding boxes and text on the video feed
import math # used for rounding confidence percentage up to a whole number
import time # used for delays and timers 
import serial# used for serial communication with the ESP32 
from ultralytics import YOLO# used for person detection using the YOLO model
from picamera2 import Picamera2# used for capturing video feed from the Raspberry Pi camera

# Initialize the camera 
cap = Picamera2()# creates camera object
config = cap.create_preview_configuration(main={"format": "BGR888", "size": (320, 240)}, buffer_count=2, queue=False)#allocates 2 frame buffers to store frames in memory #waits for new frame instead of using last frame 
cap.configure(config)# applies configuration to the camera object
cap.start()# starts the camera capture

model = YOLO('yolov8n_ncnn_model')# ncnn optimised model # loads the YOLO model for person detection


with open('classes.txt', 'r') as f:# opens the classes file and reads the class names
    classNames = f.read().splitlines()# splits the class names into a list 

previous_center_y = None    #stores previous center y coordinate of the detected person to calculate downward movement
possible_fall = False   #stores whether a possible fall has been detected
fall_start_time = None  #stores the time when a possible fall was first detected

# Initialize serial communication with the ESP32
esp32 = serial.Serial(
    '/dev/ttyUSB0',
    115200,
    timeout=0.2
)

time.sleep(2)# Wait for the esp32 serial connection to establish

# Stores the last command and time it was sent (used in send_command)
last_command = None
last_command_time = 0
# Used to decide when to roam if the person is lost
last_seen_time = None
PERSON_LOST_TIMEOUT = 1.0# 1 sec wait to stop unnesacery switching between follow and roam
# Proportional movement settings
BASE_POWER = 85
KP = 0.5

# Sends movement commands to MotorTest.c on the ESP32
def send_command(command):
    global last_command, last_command_time

    current_time = time.monotonic()
    # Limit consecutive PWM commands
    if command.startswith("PWM:") and last_command:
        if last_command.startswith("PWM:"):
            if current_time - last_command_time < 0.35:
                return
                
    # Avoid sending the same command again within 0.25 seconds 
    if command == last_command:
        if current_time - last_command_time < 0.25:
            return

    print("Sending command:", command)
    esp32.write((command + '\n').encode())# encode converts python to bytes 

    # updated variable for next command
    last_command = command
    last_command_time = current_time
  

while True:
    frame = cap.capture_array()# captures 1 frames a a numpy array
    if frame is None:
        print("Could not read from the camera.")
        break


    # Detect people only (class 0) with a confidence threshold of 50%
    results = model(frame, classes=[0], conf=0.5,imgsz=320)# 320 target image size


    annotated_frame = results[0].plot(labels=False)# creates image with bounding boxes

    person_detected = False
    for info in results:        # loops detection result
        for box in info.boxes:  # loops detected bounding box

            person_detected = True
            last_seen_time = time.monotonic()# records last seen time

            # Get the bounding box coordinates and calculate its size
            x1, y1, x2, y2 = box.xyxy[0]
            x1, y1, x2, y2 = int(x1), int(y1), int(x2), int(y2)

            width = x2 - x1
            height = y2 - y1

            center_y = (y1 + y2) / 2 # calulates vertical midpoint

            # Compare the person's centre with the frame centre for follow-me movement
            person_centre_x = (x1 + x2) / 2
            frame_centre_x = frame.shape[1] / 2
            dead_zone = 40                           # allows 40 pixels either side of the frame centre
            left_zone = frame_centre_x - dead_zone
            right_zone = frame_centre_x + dead_zone


            if person_centre_x < left_zone:
                person_position = "LEFT"

            elif person_centre_x > right_zone:
                person_position = "RIGHT"

            else:
                person_position = "CENTRE"

            print("Person centre:", person_centre_x)
            print("Frame centre:", frame_centre_x)
            print("Person position:", person_position)

            # Calculate proportional steering correction
            error = person_centre_x - frame_centre_x

            if abs(error) <= dead_zone:
                correction = 0
            elif error > dead_zone:
                correction = KP * (error - dead_zone)
            else:
                correction = KP * (error + dead_zone)

            left_power = BASE_POWER
            right_power = BASE_POWER

            if correction < 0:
                left_power += correction
            else:
                right_power -= correction

            # Limit motor power between 0 and 100
            left_power = max(0, min(100, round(left_power)))
            right_power = max(0, min(100, round(right_power)))

            print("Left power:", left_power)
            print("Right power:", right_power)
            # Calculate width-to-height ratio to check if the box is wider than tall
            if height > 0:# checks the height value 
                aspect_ratio = width / height
            else:# no value no box sets to 0 avoiding crash
                aspect_ratio = 0

            # Calculate downward movement using the previous centre Y coordinate
            if previous_center_y is not None:
                downward_movement = center_y - previous_center_y
            else:
                downward_movement = 0

            previous_center_y = center_y

            # Flag a possible fall if the centre drops over 20 pixels and the box is wider than tall
            if downward_movement > 20 and aspect_ratio > 1.0:
                print("Possible fall")
                possible_fall = True

            # Start the timer when a possible fall is first detected
            if possible_fall and aspect_ratio > 1.0:
                if fall_start_time is None:
                    fall_start_time = time.time()

            # Show a potential fall warning after 2 seconds; reset if no longer wider than tall
            if possible_fall:

                if aspect_ratio > 1.0:

                    if fall_start_time is not None:

                        time_down = time.time() - fall_start_time


                        if time_down > 2.0:
                            print("POTENTIAL FALL DETECTED")
                            cv2.putText(annotated_frame,"POTENTIAL FALL DETECTED",(10, 25),cv2.FONT_HERSHEY_SIMPLEX,0.6,(0, 0, 255),2)
                else:
                    possible_fall = False
                    fall_start_time = None



            # Get the confidence percentage and class name for the video label
            confidence = float(box.conf[0])# retrieves confidence score
            confidence_percentage = math.ceil(confidence * 100)# makes into percent
            class_id = int(box.cls[0])# retireves corresponding class
            class_name = classNames[class_id]# checks class 0 and give it its name which its person


            # Draw the bounding box and label for confidence above 50%
            if confidence_percentage > 50:
                cvzone.cornerRect(
                    annotated_frame,
                    (x1, y1, x2 - x1, y2 - y1),
                    l=9,
                    t=5,
                    rt=1,
                    colorR=(255, 0, 255)
                )

                cvzone.putTextRect(
                    annotated_frame,
                    f'{class_name} {confidence_percentage}%',# f string allows variables to be inserted directly
                    (max(0, x1), max(35, y1)),# prevents the text from being cuttoff on the top
                    scale=0.8,
                    thickness=1,
                    offset=3
                )

    

    # Stop for a possible fall, otherwise follow the person's position
    if possible_fall:
        send_command("STOP")

    elif person_detected:
        send_command(f"PWM:{left_power},{right_power}")

    # Roam if no person has been seen or the person has been lost for 1 second
    elif last_seen_time is None:
        send_command("ROAM")

    elif time.monotonic() - last_seen_time >= PERSON_LOST_TIMEOUT:
        send_command("ROAM")

    else:
        send_command("STOP")

    # Display the camera feed and exit when Q is pressed
    cv2.imshow("YOLO Camera", annotated_frame)

    # Display feedback received from ESP32
    if esp32.in_waiting:
        print(esp32.read(esp32.in_waiting)
            .decode(errors="ignore"), end="")
            
    if cv2.waitKey(1) & 0xFF == ord('q'):
        break

# Stop the robot and close the camera and serial connection when exiting
esp32.write(b'STOP\n')
esp32.flush()

cap.stop()
esp32.close()
cv2.destroyAllWindows()