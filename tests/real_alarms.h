#pragma once
// v8.17: REAL ActiveAlarms messages copied from logs/*.log ("Last JSON 649" lines): {log file, log time CST, message}.
// Updates: 11 alarm events (v7 .. north_v8_16_probe_c2, both boards) + 1 empty Update (north_ux360_reboot 16:05:25);
// Deletes: the Deleted messages that followed (full lines only).
struct RealAlarmMsg { const char *log; const char *t; const char *json; };
static const RealAlarmMsg REAL_ALARM_UPDATES[] = {
  {"north_modeoff.log", "14:33:23.539", "{\"ActiveAlarms\":{\"Update\":{\"1796848396.000\":{\"AlarmId\":\"SOP 004.00\",\"Origin\":\"SERIAL0002\",\"Reported\":\"1796848396\",\"Level\":\"2\",\"B\":\"1\"},\"1796848396.001\":{\"AlarmId\":\"SOP 004.02\",\"Origin\":\"SERIAL0002\",\"Reported\":\"1796848396\",\"Level\":\"2\",\"B\":\"1\"}}}}"},
  {"north_ux360_reboot.log", "16:05:25.684", "{\"ActiveAlarms\":{\"Update\":{}}}"},
  {"north_v8_10.log", "16:07:44.485", "{\"ActiveAlarms\":{\"Update\":{\"1796854058.000\":{\"AlarmId\":\"SOP 004.00\",\"Origin\":\"SERIAL0002\",\"Reported\":\"1796854058\",\"Level\":\"2\",\"B\":\"1\"},\"1796854058.001\":{\"AlarmId\":\"SOP 004.02\",\"Origin\":\"SERIAL0002\",\"Reported\":\"1796854058\",\"Level\":\"2\",\"B\":\"1\"}}}}"},
  {"north_v8_14_flash1.log", "17:51:20.958", "{\"ActiveAlarms\":{\"Update\":{\"1796860275.000\":{\"AlarmId\":\"SOP 004.00\",\"Origin\":\"SERIAL0002\",\"Reported\":\"1796860275\",\"Level\":\"2\",\"B\":\"1\"},\"1796860275.001\":{\"AlarmId\":\"SOP 004.02\",\"Origin\":\"SERIAL0002\",\"Reported\":\"1796860275\",\"Level\":\"2\",\"B\":\"1\"}}}}"},
  {"north_v8_16_probe_c2.log", "20:04:22.316", "{\"ActiveAlarms\":{\"Update\":{\"1796868256.000\":{\"AlarmId\":\"SOP 004.00\",\"Origin\":\"SERIAL0002\",\"Reported\":\"1796868256\",\"Level\":\"2\",\"B\":\"1\"},\"1796868256.001\":{\"AlarmId\":\"SOP 004.02\",\"Origin\":\"SERIAL0002\",\"Reported\":\"1796868256\",\"Level\":\"2\",\"B\":\"1\"}}}}"},
  {"v7.log", "11:02:50.310", "{\"ActiveAlarms\":{\"Update\":{\"1796835762.000\":{\"AlarmId\":\"SOP 004.00\",\"Origin\":\"SERIAL0001\",\"Reported\":\"1796835762\",\"Level\":\"2\",\"B\":\"1\"},\"1796835762.001\":{\"AlarmId\":\"SOP 004.02\",\"Origin\":\"SERIAL0001\",\"Reported\":\"1796835762\",\"Level\":\"2\",\"B\":\"1\"}}}}"},
  {"v7.log", "11:03:55.802", "{\"ActiveAlarms\":{\"Update\":{\"1796835827.000\":{\"AlarmId\":\"SOP 004.00\",\"Origin\":\"SERIAL0001\",\"Reported\":\"1796835827\",\"Level\":\"2\",\"B\":\"1\"},\"1796835827.001\":{\"AlarmId\":\"SOP 004.02\",\"Origin\":\"SERIAL0001\",\"Reported\":\"1796835827\",\"Level\":\"2\",\"B\":\"1\"}}}}"},
  {"v8.log", "11:31:26.345", "{\"ActiveAlarms\":{\"Update\":{\"1796837478.000\":{\"AlarmId\":\"SOP 004.00\",\"Origin\":\"SERIAL0001\",\"Reported\":\"1796837478\",\"Level\":\"2\",\"B\":\"1\"},\"1796837478.001\":{\"AlarmId\":\"SOP 004.02\",\"Origin\":\"SERIAL0001\",\"Reported\":\"1796837478\",\"Level\":\"2\",\"B\":\"1\"}}}}"},
  {"v8_1.log", "11:45:20.490", "{\"ActiveAlarms\":{\"Update\":{\"1796838313.000\":{\"AlarmId\":\"SOP 004.00\",\"Origin\":\"SERIAL0001\",\"Reported\":\"1796838313\",\"Level\":\"2\",\"B\":\"1\"},\"1796838313.001\":{\"AlarmId\":\"SOP 004.02\",\"Origin\":\"SERIAL0001\",\"Reported\":\"1796838313\",\"Level\":\"2\",\"B\":\"1\"}}}}"},
  {"v8_2.log", "12:00:53.516", "{\"ActiveAlarms\":{\"Update\":{\"1796839247.000\":{\"AlarmId\":\"SOP 004.00\",\"Origin\":\"SERIAL0001\",\"Reported\":\"1796839247\",\"Level\":\"2\",\"B\":\"1\"},\"1796839247.001\":{\"AlarmId\":\"SOP 004.02\",\"Origin\":\"SERIAL0001\",\"Reported\":\"1796839247\",\"Level\":\"2\",\"B\":\"1\"}}}}"},
  {"v8_3.log", "12:11:49.853", "{\"ActiveAlarms\":{\"Update\":{\"1796839905.000\":{\"AlarmId\":\"SOP 004.00\",\"Origin\":\"SERIAL0001\",\"Reported\":\"1796839905\",\"Level\":\"2\",\"B\":\"1\"},\"1796839905.001\":{\"AlarmId\":\"SOP 004.02\",\"Origin\":\"SERIAL0001\",\"Reported\":\"1796839905\",\"Level\":\"2\",\"B\":\"1\"}}}}"},
  {"v8_4_bw20.log", "12:47:42.024", "{\"ActiveAlarms\":{\"Update\":{\"1796842056.000\":{\"AlarmId\":\"SOP 004.00\",\"Origin\":\"SERIAL0001\",\"Reported\":\"1796842056\",\"Level\":\"2\",\"B\":\"1\"},\"1796842056.001\":{\"AlarmId\":\"SOP 004.02\",\"Origin\":\"SERIAL0001\",\"Reported\":\"1796842056\",\"Level\":\"2\",\"B\":\"1\"}}}}"},
};
static const RealAlarmMsg REAL_ALARM_DELETES[] = {
  {"north_modeoff.log", "14:33:48.678", "{\"ActiveAlarms\":{\"Deleted\":[\"1796848396.000\",\"1796848396.001\"]}}"},
  {"north_v8_14_flash1.log", "17:51:23.751", "{\"ActiveAlarms\":{\"Deleted\":[\"1796860275.000\",\"1796860275.001\"]}}"},
  {"north_v8_16_probe_c2.log", "20:04:24.868", "{\"ActiveAlarms\":{\"Deleted\":[\"1796868256.000\",\"1796868256.001\"]}}"},
  {"v7.log", "11:02:52.962", "{\"ActiveAlarms\":{\"Deleted\":[\"1796835762.000\",\"1796835762.001\"]}}"},
  {"v7.log", "11:04:06.448", "{\"ActiveAlarms\":{\"Deleted\":[\"1796835827.000\",\"1796835827.001\"]}}"},
  {"v8.log", "11:31:37.492", "{\"ActiveAlarms\":{\"Deleted\":[\"1796837478.000\",\"1796837478.001\"]}}"},
  {"v8_1.log", "11:45:39.011", "{\"ActiveAlarms\":{\"Deleted\":[\"1796838313.000\",\"1796838313.001\"]}}"},
  {"v8_2.log", "12:00:56.432", "{\"ActiveAlarms\":{\"Deleted\":[\"1796839247.000\",\"1796839247.001\"]}}"},
  {"v8_3.log", "12:12:00.903", "{\"ActiveAlarms\":{\"Deleted\":[\"1796839905.000\",\"1796839905.001\"]}}"},
};
