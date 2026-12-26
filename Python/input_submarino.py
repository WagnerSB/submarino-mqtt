# -*- coding: utf-8 -*-
import paho.mqtt.client as mqtt #import library
import serial
import time

MQTT_BROKER = "localhost"
MQTT_TOPIC = "submarine"

serial_port = 'COM10'
baud_rate = 9600

ser = serial.Serial(serial_port, baud_rate)

client = mqtt.Client("SubamrineOperator")
client.connect(MQTT_BROKER, 1883)

while True:
    try:
        # Lê uma linha do monitor serial 
        line = ser.readline().decode().strip()
        client.publish(MQTT_TOPIC,format(line))
        print("Published: {}".format(line))
        time.sleep(0.05)

    except KeyboardInterrupt:
        ser.close()
        client.disconnect()  
        break