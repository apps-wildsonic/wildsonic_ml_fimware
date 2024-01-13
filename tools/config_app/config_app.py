import tkinter as tk
from tkinter import ttk, filedialog
import configparser
import re
from datetime import datetime, timedelta

LOWER_CUTOFF_FREQ_INI_FIELD = "lower_cutoff_frequency"
UPPER_CUTOFF_FREQ_INI_FIELD = "upper_cutoff_frequency"

class ConfigGeneratorApp:
    def __init__(self, master):
        self.master = master
        self.master.title("WildSonic Configuration INI File Generator")

        self.config_params = [
            # Display name, INI field name, menu type, max per row, Is number, Is Integer, values, default value
            ("System Time Offset (seconds)\n"
             "Recorder will be programmed with\n"
             "current time plus this offset.", "system_time_offset", "text-box", 1, True, True, (0,100000), 60),
            ("Bits per Sample", "bits_per_sample", "drop-down", 3, True, True, [16, 32], 16),
            ("Sampling Rate (Hz)", "sampling_frequency", "drop-down", 3, True, True, [16000, 22050, 24000, 32000, 44100, 48000, 96000], 44100),
            ("Number of Channels", "number_of_channels", "drop-down", 3, True, True, [1, 2], 1),
            ("Time Per audio file recording\n(seconds)", "record_length", "text-box", 3, True, True, (0, 86400), 60),
            ("Sleep time between audio file recordings\n(seconds)", "sleep_interval", "text-box", 3, True, True, (0, 86400), 0),
            ("Microphone Gain (dB)", "mic_gain", "slider", 3, True, False, (-24, 24), 0),
            ("Date Range (format YYYY/MM/DD-YYYY/MM/DD)\nLeave blank if everyday recording", "date_range", "date-range-text-box", 2, False, False, None, None),
            ("Time Range (format HH:MM:SS-HH:MM:SS)\nLeave blank if all-day recording", "time_of_day", "time-range-text-box", 2, False, False, None, None),
            ("Days of Week", "days_of_week", "day-of-week-checkboxes", 2, False, False, ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"], [1, 1, 1, 1, 1, 1, 1]),
            ("Folder Structure", "folder_structure", "drop-down", 2, False, False, ["flat", "daily", "hourly"], "hourly"),
            ("Lower Cutoff Frequency", LOWER_CUTOFF_FREQ_INI_FIELD, "text-box", 2, True, True, (0, None), 0),
            ("Upper Cutoff Frequency", UPPER_CUTOFF_FREQ_INI_FIELD, "text-box", 2, True, True, (0, None), 100000),
            ("Transmission Mode", "transmission_mode", "drop-down", 2, False, False, ["2G", "3G", "4G"], "4G"),
            ("SMS Status Frequency (seconds)", "sms_frequency", "slider", 2, True, True, (300, 86400), 3600),
        ]

        self.create_widgets()

    def create_widgets(self):

        MAX_ROW_LIMIT = 100000

        row_counter = 0
        row_limit = MAX_ROW_LIMIT
        row_frame = self.master

        for param_name, ini_field, menu_type, max_row_count, _, _, values, default in self.config_params:


            row_limit = min(row_limit, max_row_count)

            newrow = False
            position_args = {}
            if row_limit == 1:
                row_counter = 0
                row_limit = MAX_ROW_LIMIT
                row_frame = self.master
            elif row_counter >= row_limit:
                row_counter = 1
                row_frame = tk.Frame(self.master)
                row_frame.pack(pady=5)
                row_limit = MAX_ROW_LIMIT
            else:
                if row_counter == 0:
                    row_frame = tk.Frame(self.master)
                    row_frame.pack(pady=5)
                position_args = {"side":tk.LEFT}
                row_counter += 1
                if row_counter == row_limit:
                    row_counter = 0
                    row_limit = MAX_ROW_LIMIT

            item_frame = tk.Frame(row_frame)
            item_frame.pack(padx=5, pady=5, **position_args)

            label = tk.Label(item_frame, text=param_name)
            label.pack(pady=5)

            if menu_type == "drop-down":
                menu = ttk.Combobox(item_frame, values=values, state="readonly")
                menu.pack(pady=5)
                if default is not None:
                    menu.set(default)
            elif menu_type == "slider":
                menu = tk.Scale(item_frame, from_=values[0], to=values[1], orient=tk.HORIZONTAL)
                menu.pack(pady=5)
                if default is not None:
                    menu.set(default)
            elif menu_type == "text-box":
                menu = tk.Entry(item_frame)
                menu.pack(pady=5)
                if default is not None:
                    menu.insert(0, str(default))  # Set default value
            elif menu_type == "date-range-text-box":
                # Of the form: "YYYY/MM/DD-YYYY/MM/DD"
                frame = tk.Frame(item_frame)
                frame.pack(pady=5)
                text_boxes = [tk.Entry(frame) for _ in range(2)]
                for text_box in text_boxes:
                    text_box.pack(padx=1, side=tk.LEFT)
                menu = text_boxes
                if default is not None:
                    menu.set(default)
            elif menu_type == "time-range-text-box":
                # Of the form: "HH:MM:SS-HH:MM:SS"
                frame = tk.Frame(item_frame)
                frame.pack(pady=5)
                text_boxes = [tk.Entry(frame) for _ in range(2)]
                for text_box in text_boxes:
                    text_box.pack(padx=1, side=tk.LEFT)
                menu = text_boxes
                if default is not None:
                    menu.set(default)
            elif menu_type == "day-of-week-checkboxes":
                # Of the form: "Mon,Tue,Wed,Thu,Fri,Sat,Sun"
                frame = tk.Frame(item_frame)
                frame.pack(pady=5)
                checkboxes = [tk.IntVar() for _ in range(7)]

                checkbox_row_1 = tk.Frame(frame)
                checkbox_row_1.pack(pady=1)
                for i, day in enumerate(["Mon", "Tue", "Wed"]):
                    checkbox = tk.Checkbutton(checkbox_row_1, text=day, variable=checkboxes[i])
                    checkbox.pack(side=tk.LEFT)

                checkbox_row_2 = tk.Frame(frame)
                checkbox_row_2.pack(pady=1)
                for i, day in enumerate(["Thu", "Fri"]):
                    checkbox = tk.Checkbutton(checkbox_row_2, text=day, variable=checkboxes[i+3])
                    checkbox.pack(side=tk.LEFT)

                checkbox_row_3 = tk.Frame(frame)
                checkbox_row_3.pack(pady=1)

                for i, day in enumerate(["Sat", "Sun"]):
                    checkbox = tk.Checkbutton(checkbox_row_3, text=day, variable=checkboxes[i+5])
                    checkbox.pack(side=tk.LEFT)

                menu = checkboxes
                if default is not None:
                    for i, day in enumerate(default):
                        checkboxes[i].set(int(day))
            elif menu_type == "checkboxes":
                frame = tk.Frame(item_frame)
                frame.pack(pady=5)
                checkboxes = [tk.IntVar() for _ in values]
                for i, value in enumerate(values):
                    checkbox = tk.Checkbutton(frame, text=value, variable=checkboxes[i])
                    checkbox.pack(side=tk.LEFT)
                menu = checkboxes
                menu.set(default)

            setattr(self, ini_field, menu)

        save_button = tk.Button(self.master, text="Save Config", command=self.save_config)
        save_button.pack(pady=10)

    def save_config(self):
        config_values = {}

        system_time_offset = 0

        for param_name, ini_field, menu_type, _, is_number, is_integer, values, default in self.config_params:


            if menu_type == "date-range-text-box":
                value = [text_box.get() for text_box in getattr(self, ini_field)]

                # Validate date format
                add_comment = False
                for index, date in enumerate(value):
                    if not re.match(r"\d{4}/\d{2}/\d{2}", date):
                        value[index] = "9999/99/99"
                        add_comment = True
                value = "-".join(value)
                if add_comment:
                    value += " # 9999/99/99 value indicates no date selected"

            elif menu_type == "time-range-text-box":
                value = [text_box.get() for text_box in getattr(self, ini_field)]

                # Validate time format
                for index, time in enumerate(value):
                    if not re.match(r"\d{2}:\d{2}:\d{2}", time):
                        if index == 0:
                            value[index] = "00:00:00"
                        else:
                            value[index] = "24:00:00"
                value = "-".join(value)

            elif menu_type == "day-of-week-checkboxes":
                value = [var.get() for var in getattr(self, ini_field)]
                value = "".join([day for i, day in enumerate(["M", "T", "W", "R", "F", "S", "U"]) if value[i] == 1])
                if value == "":
                    value = "X # X value indicates no day selected"
            elif menu_type == "checkboxes":
                value = [var.get() for var in getattr(self, ini_field)]
            else:

                value = getattr(self, ini_field).get()

                if is_number:
                    try:
                        value = float(value)

                        if is_integer:
                            value = int(value)

                        # values is a range
                        if values is not None and isinstance(values, tuple):
                            # Clip value to range
                            min_value, max_value = values

                            if min_value is not None:
                                value = max(value, min_value)

                            if max_value is not None:
                                value = min(value, max_value)

                    except ValueError:
                        value = default

                if ini_field == "system_time_offset":
                    if value is not None:
                        system_time_offset = value

                    # Don't save system time offset to config file
                    continue


            config_values[ini_field] = value

        # Check if lower frequency is valid and is a number
        try:
            lower_cutoff_frequency = int(config_values[LOWER_CUTOFF_FREQ_INI_FIELD])
            if lower_cutoff_frequency is None or \
                lower_cutoff_frequency == "" or \
                    lower_cutoff_frequency < 0 or \
                    (lower_cutoff_frequency > config_values["sampling_frequency"] // 2):
                config_values[LOWER_CUTOFF_FREQ_INI_FIELD] = 0
            else:
                config_values[LOWER_CUTOFF_FREQ_INI_FIELD] = lower_cutoff_frequency
        except ValueError:
            config_values[LOWER_CUTOFF_FREQ_INI_FIELD] = 0

        # Check if upper frequency is valid and is a number
        try:
            upper_cutoff_frequency = config_values[UPPER_CUTOFF_FREQ_INI_FIELD]
            if upper_cutoff_frequency is None or \
                upper_cutoff_frequency == "" or \
                    upper_cutoff_frequency < 0 or \
                    (upper_cutoff_frequency > config_values["sampling_frequency"] // 2):
                config_values[UPPER_CUTOFF_FREQ_INI_FIELD] = config_values["sampling_frequency"] // 2
            else:
                config_values[UPPER_CUTOFF_FREQ_INI_FIELD] = upper_cutoff_frequency
        except ValueError:
            config_values[UPPER_CUTOFF_FREQ_INI_FIELD] = config_values["sampling_frequency"] // 2

        # Check if lower frequency is lower than upper frequency
        if config_values[LOWER_CUTOFF_FREQ_INI_FIELD] >= config_values[UPPER_CUTOFF_FREQ_INI_FIELD]:
            config_values[LOWER_CUTOFF_FREQ_INI_FIELD] = 0
            config_values[UPPER_CUTOFF_FREQ_INI_FIELD] = config_values["sampling_frequency"] // 2

        current_time = datetime.utcnow()
        # Add system time offset to current time
        current_time += timedelta(seconds=system_time_offset)
        config_values["system_time"] = current_time.strftime("%Y/%m/%d %H:%M:%S")

        # Write the config to an INI file
        config = configparser.ConfigParser()
        config.add_section("Config")
        for key, value in config_values.items():
            config.set("Config", key, str(value))

        # Save as file name "config.ini"
        file_name = "config.ini"

        # Directory must be a volume in the system
        directory = filedialog.askdirectory(
            title="Select SD Card Volume to save configuration file",
            mustexist=True,
            initialdir=".")

        if directory is not None and directory != "":
            file_path = f"{directory}/{file_name}"
            with open(file_path, "w") as config_file:
                config.write(config_file)

            print(f"Config saved successfully to: {file_path}")


if __name__ == "__main__":
    root = tk.Tk()
    app = ConfigGeneratorApp(root)
    root.mainloop()
