HMSoft Application and V707 Firmware for HM10 BLE Module

This directory contains the HMSoft application along with the V707 firmware version bin file for the HM10 BLE module.

Steps to update the firmware:

1. Connect a USB to TTL converter with the HM10 BLE module.

2. First, check the current firmware version of the BLE module by sending "AT+VERR?\r\n" or "AT+VERS?\r\n" or "AT+VERSION?\r\n".

3. If it is not V707, open the HMSoft application available in the present directory.

4. Choose the proper COM port and the bin file present in the same directory, then flash the firmware.

5. Once successfully updated, check the baud rate by sending an "AT\r\n" command and observe the "OK" response.

6. If the baud rate is not 115200, set it to 115200 by sending "AT+BAUD4". Cross-verify that it updated properly and that it retains the setting after a power cycle.

7. Now check the firmware version; it should be V707.