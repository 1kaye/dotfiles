#include "desktop_common.h"

static void format_duration(int minutes, char *out, size_t out_sz) {
  out[0] = '\0';
  if (minutes <= 0) return;
  if (minutes < 60) {
    snprintf(out, out_sz, "%dm", minutes);
  } else if (minutes % 60 == 0) {
    snprintf(out, out_sz, "%dh", minutes / 60);
  } else {
    snprintf(out, out_sz, "%dh %dm", minutes / 60, minutes % 60);
  }
}

static void format_rate(double rate, char *out, size_t out_sz) {
  if (rate < 0.0) rate = -rate;
  snprintf(out, out_sz, "%.1f", rate);
  size_t len = strlen(out);
  if (len >= 2 && out[len - 2] == '.' && out[len - 1] == '0') {
    out[len - 2] = '\0';
  }
}

static bool find_system_battery(const char *ps_root, char *bat_dir_out,
                                size_t out_sz, bool *ac_online_out) {
  bat_dir_out[0] = '\0';
  *ac_online_out = false;

  DIR *d = opendir(ps_root);
  if (!d) return false;

  char best_bat[256] = "";
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (ent->d_name[0] == '.') continue;
    char dir[PATH_MAX], type_p[PATH_MAX], type_val[64];
    if (!path_join(dir, sizeof(dir), ps_root, ent->d_name)) continue;
    if (!path_join(type_p, sizeof(type_p), dir, "type")) continue;
    if (!read_small_file(type_p, type_val, sizeof(type_val))) continue;

    if (strcmp(type_val, "Mains") == 0 || strcmp(type_val, "USB") == 0) {
      char online_p[PATH_MAX], online_val[32];
      if (path_join(online_p, sizeof(online_p), dir, "online") &&
          read_small_file(online_p, online_val, sizeof(online_val)) &&
          strcmp(online_val, "1") == 0) {
        *ac_online_out = true;
      }
      continue;
    }

    if (strcmp(type_val, "Battery") == 0) {
      char scope_p[PATH_MAX], scope_val[64];
      if (path_join(scope_p, sizeof(scope_p), dir, "scope") &&
          read_small_file(scope_p, scope_val, sizeof(scope_val)) &&
          strcmp(scope_val, "Device") == 0) {
        continue;
      }
      char pres_p[PATH_MAX];
      long long pres = 1;
      if (path_join(pres_p, sizeof(pres_p), dir, "present") &&
          read_sysfs_ll(pres_p, &pres) && pres == 0) {
        continue;
      }

      if (!best_bat[0] || strcmp(ent->d_name, best_bat) < 0) {
        snprintf(best_bat, sizeof(best_bat), "%s", ent->d_name);
      }
    }
  }
  closedir(d);

  if (!best_bat[0]) return false;
  snprintf(bat_dir_out, out_sz, "%s/%s", ps_root, best_bat);
  return true;
}

static bool read_bat_ll(const char *bat_dir, const char *attr, long long *out) {
  char p[PATH_MAX];
  snprintf(p, sizeof(p), "%s/%s", bat_dir, attr);
  return read_sysfs_ll(p, out);
}

static bool read_bat_str(const char *bat_dir, const char *attr, char *out,
                         size_t out_sz) {
  char p[PATH_MAX];
  snprintf(p, sizeof(p), "%s/%s", bat_dir, attr);
  return read_small_file(p, out, out_sz);
}

int main(int argc, char **argv) {
  bool shell_output = false;
  if (argc == 1) {
    /* default text mode */
  } else if (argc == 2 && strcmp(argv[1], "--shell") == 0) {
    shell_output = true;
  } else {
    fprintf(stderr, "Usage: battery-status [--shell]\n");
    return 2;
  }

  const char *ps_root = getenv("DESKTOP_POWER_SUPPLY_PATH");
  if (!ps_root || !ps_root[0]) ps_root = "/sys/class/power_supply";

  char state_dir[PATH_MAX];
  const char *env_sdir = getenv("DESKTOP_BATTERY_STATE_DIR");
  if (env_sdir && env_sdir[0]) {
    snprintf(state_dir, sizeof(state_dir), "%s", env_sdir);
  } else {
    char sh[PATH_MAX];
    get_state_home(sh, sizeof(sh));
    path_join(state_dir, sizeof(state_dir), sh, "desktop/battery");
  }

  char bat_dir[PATH_MAX];
  bool ac_online = false;
  if (!find_system_battery(ps_root, bat_dir, sizeof(bat_dir), &ac_online)) {
    return 0;
  }

  /* Energy / charge readings in Wh */
  double energy = 0.0, energy_full = 0.0, energy_full_design = 0.0;
  bool has_energy = false, has_full = false, has_design = false;

  long long e_now = 0, e_full = 0, e_design = 0;
  if (read_bat_ll(bat_dir, "energy_full", &e_full) && e_full > 0) {
    energy_full = (double)e_full / 1e6;
    has_full = true;
    if (read_bat_ll(bat_dir, "energy_now", &e_now) && e_now >= 0) {
      energy = (double)e_now / 1e6;
      has_energy = true;
    }
    if (read_bat_ll(bat_dir, "energy_full_design", &e_design) && e_design > 0) {
      energy_full_design = (double)e_design / 1e6;
      has_design = true;
    }
  } else if (read_bat_ll(bat_dir, "charge_full", &e_full) && e_full > 0) {
    long long v_uv = 0;
    if (!read_bat_ll(bat_dir, "voltage_min_design", &v_uv) || v_uv <= 0) {
      if (!read_bat_ll(bat_dir, "voltage_now", &v_uv) || v_uv <= 0) {
        v_uv = 10000000LL;
      }
    }
    double volts = (double)v_uv / 1e6;
    energy_full = ((double)e_full / 1e6) * volts;
    has_full = true;
    if (read_bat_ll(bat_dir, "charge_now", &e_now) && e_now >= 0) {
      energy = ((double)e_now / 1e6) * volts;
      has_energy = true;
    }
    if (read_bat_ll(bat_dir, "charge_full_design", &e_design) && e_design > 0) {
      energy_full_design = ((double)e_design / 1e6) * volts;
      has_design = true;
    }
  }

  /* Percentage */
  long long cap_ll = -1;
  int percentage = 0;
  if (read_bat_ll(bat_dir, "capacity", &cap_ll) && cap_ll >= 0) {
    percentage = (int)cap_ll;
  } else if (has_energy && has_full && energy_full > 0.0) {
    percentage = (int)llround((energy / energy_full) * 100.0);
  }
  if (percentage < 0) percentage = 0;
  if (percentage > 100) percentage = 100;

  /* Instantaneous power rate (W) */
  double power_rate_raw = 0.0;
  long long p_uw = 0, i_ua = 0, v_uv = 0;
  if (read_bat_ll(bat_dir, "power_now", &p_uw)) {
    power_rate_raw = fabs((double)p_uw / 1e6);
  } else if (read_bat_ll(bat_dir, "current_now", &i_ua) &&
             read_bat_ll(bat_dir, "voltage_now", &v_uv)) {
    power_rate_raw = fabs(((double)i_ua * (double)v_uv) / 1e12);
  }

  char power_rate[32];
  format_rate(power_rate_raw, power_rate, sizeof(power_rate));

  /* Normalized state string */
  char raw_status[64] = "";
  read_bat_str(bat_dir, "status", raw_status, sizeof(raw_status));
  const char *state = "unknown";
  if (strcmp(raw_status, "Charging") == 0) {
    state = "charging";
  } else if (strcmp(raw_status, "Discharging") == 0) {
    state = "discharging";
  } else if (strcmp(raw_status, "Full") == 0) {
    state = "fully-charged";
  } else if (strcmp(raw_status, "Not charging") == 0) {
    state = "pending-charge";
  }

  /* Charge thresholds from sysfs */
  long long sysfs_end = -1, sysfs_start = -1;
  bool has_sysfs_end =
      read_bat_ll(bat_dir, "charge_control_end_threshold", &sysfs_end);
  bool has_sysfs_start =
      read_bat_ll(bat_dir, "charge_control_start_threshold", &sysfs_start);

  int threshold_end = 0;
  int threshold_start = 0;
  if (has_sysfs_end && sysfs_end > 0 && sysfs_end < 100) {
    threshold_end = (int)sysfs_end;
    if (has_sysfs_start && sysfs_start > 0 && sysfs_start < threshold_end) {
      threshold_start = (int)sysfs_start;
    }
  }

  int charge_limit = (threshold_end > 0) ? threshold_end : 100;

  /* Remaining time */
  int minutes_remaining = 0;
  if (has_energy && has_full && power_rate_raw > 0.2) {
    double hours = 0.0;
    if (strcmp(state, "charging") == 0) {
      hours = (energy_full * (double)charge_limit / 100.0 - energy) /
              power_rate_raw;
    } else if (strcmp(state, "discharging") == 0) {
      hours = energy / power_rate_raw;
    }
    if (hours > 0.0) {
      minutes_remaining = (int)(hours * 60.0 + 0.5);
    }
  }
  char time_remaining[32];
  format_duration(minutes_remaining, time_remaining, sizeof(time_remaining));

  bool charge_idle = (power_rate_raw <= 0.2);

  bool charge_holding = false;
  if (ac_online && threshold_end > 0) {
    if (strcmp(state, "pending-charge") == 0) {
      charge_holding = true;
    } else if (strcmp(state, "fully-charged") == 0 && percentage < 99) {
      charge_holding = true;
    } else if (strcmp(state, "charging") == 0 && charge_idle &&
               threshold_end < 99 && percentage >= threshold_end) {
      charge_holding = true;
    }
  }

  int capacity_wh = has_full ? (int)energy_full : 0;

  int health = 0;
  if (has_full && has_design && energy_full > 0.0 && energy_full_design > 0.0) {
    double pct = (energy_full / energy_full_design) * 100.0;
    if (pct > 100.0) pct = 100.0;
    if (pct > 0.0) health = (int)(pct + 0.5);
  }

  long long cycles = -1;
  bool has_cycles = read_bat_ll(bat_dir, "cycle_count", &cycles);

  if (shell_output) {
    printf("percentage\t%d%%\n", percentage);
    printf("state\t%s\n", charge_holding ? "holding" : state);
    printf("rate\t%sW\n", power_rate);
    printf("size\t%dWh\n", capacity_wh);
    printf("time\t%s\n", time_remaining);
    if (health > 0) printf("health\t%d%%\n", health);
    if (has_cycles) printf("cycles\t%lld\n", cycles);

    if (threshold_end > 0) {
      if (threshold_start > 0 && threshold_start != threshold_end) {
        printf("threshold\t%d-%d%%\n", threshold_start, threshold_end);
      } else {
        printf("threshold\t%d%%\n", threshold_end);
      }
    }

    int limit_supported = has_sysfs_end ? 1 : 0;
    printf("limit_supported\t%d\n", limit_supported);

    if (limit_supported) {
      const char *limit_state =
          (threshold_end > 0 && threshold_end < 100) ? "on" : "off";
      int limit_end = (threshold_end > 0) ? threshold_end : 80;
      printf("limit_state\t%s\n", limit_state);
      printf("limit_mode\tthreshold\n");
      printf("limit_end\t%d\n", limit_end);
      if (threshold_start > 0) {
        printf("limit_start\t%d\n", threshold_start);
      }
    }
    return 0;
  }

  /* Default single-line summary format */
  bool battery_full = false;
  if (strcmp(state, "fully-charged") == 0) {
    battery_full = true;
  } else if (ac_online && percentage >= 100) {
    if (strcmp(state, "discharging") != 0 || charge_idle) {
      battery_full = true;
    }
  }

  char line[256];
  int pos = snprintf(line, sizeof(line), "%d%%", percentage);

  if (charge_holding) {
    if (threshold_start > 0 && threshold_start != threshold_end) {
      pos += snprintf(line + pos, sizeof(line) - (size_t)pos,
                      " \xc2\xb7 Holding at %d-%d%%", threshold_start,
                      threshold_end);
    } else {
      pos += snprintf(line + pos, sizeof(line) - (size_t)pos,
                      " \xc2\xb7 Holding at %d%%", threshold_end);
    }
  } else if (battery_full) {
    pos += snprintf(line + pos, sizeof(line) - (size_t)pos,
                    " \xc2\xb7 Fully charged");
  } else if (time_remaining[0] && strcmp(state, "charging") == 0) {
    pos += snprintf(line + pos, sizeof(line) - (size_t)pos,
                    " \xc2\xb7 %s to full", time_remaining);
  } else if (time_remaining[0]) {
    pos += snprintf(line + pos, sizeof(line) - (size_t)pos,
                    " \xc2\xb7 %s left", time_remaining);
  }

  if (!charge_holding && !battery_full && !charge_idle) {
    const char *arrow =
        (strcmp(state, "charging") == 0) ? "\xe2\x86\x91" : "\xe2\x86\x93";
    if (capacity_wh > 0) {
      snprintf(line + pos, sizeof(line) - (size_t)pos,
               " \xc2\xb7 %s %sW / %dWh", arrow, power_rate, capacity_wh);
    } else {
      snprintf(line + pos, sizeof(line) - (size_t)pos, " \xc2\xb7 %s %sW",
               arrow, power_rate);
    }
  } else if (capacity_wh > 0) {
    snprintf(line + pos, sizeof(line) - (size_t)pos, " \xc2\xb7 %dWh",
             capacity_wh);
  }

  printf("%s\n", line);
  return 0;
}
