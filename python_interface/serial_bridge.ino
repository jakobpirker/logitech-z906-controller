constexpr unsigned long BAUD_RATE = 57600;
constexpr uint8_t POWER_PIN = 6;

void setup() {
  Serial.begin(BAUD_RATE);
  Serial1.begin(BAUD_RATE, SERIAL_8O1);
  pinMode(POWER_PIN, OUTPUT);
  digitalWrite(POWER_PIN, HIGH);
}

void loop() {
  while (Serial.available()) Serial1.write(Serial.read());
  while (Serial1.available()) Serial.write(Serial1.read());
}