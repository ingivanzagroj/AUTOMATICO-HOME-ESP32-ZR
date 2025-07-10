#include <Arduino.h>
#include "TerminalColors.h"

// put function declarations here:

void setup()
{
  // put your setup code here, to run once:
  Serial.begin(115200);
  Serial.println("Hello World");
  pinMode(LED_BUILTIN, OUTPUT);
}

void loop()
{

  digitalWrite(LED_BUILTIN, HIGH);
  delay(1000);
  digitalWrite(LED_BUILTIN, LOW);
  delay(1000);
  
}

// put function definitions here: