#pragma once
#include <Arduino.h>
#include "astro.h"
// Email the chart and today's reading over WiFi (SMTP over TLS, port 465).
// Works with Gmail using an app password.

// SETUP > EMAIL: sender address, app password, server, test email.
void emailSettings();
// MORE > EMAIL MY READING: builds the report for the active person and sends it.
void emailReading(const Chart &natal, const Chart &now, bool clockOk);
