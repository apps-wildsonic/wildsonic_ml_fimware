import tkinter as tk
from tkinter import ttk, filedialog
import configparser
import re
from datetime import datetime, timedelta
import os
import sys
from tkinter import messagebox

LOWER_CUTOFF_FREQ_INI_FIELD = "lower_cutoff_frequency"
UPPER_CUTOFF_FREQ_INI_FIELD = "upper_cutoff_frequency"
DATE_RANGE_INI_FIELD = "date_range"
TIME_OF_DAY_INI_FIELD = "time_of_day"
APP_VERSION = "1.0.1"

class ConfigGeneratorApp:
    def __init__(self, master):
        self.master = master
        self.master.title("WildSonic Configuration INI File Generator " + APP_VERSION)
        script_dir = os.path.dirname(__file__)

        platform = sys.platform.lower()
        if platform.startswith('win'):
            icon_path = os.path.join(script_dir, r"favicon.ico")

            try:
                from ctypes import windll  # Only exists on Windows.

                myappid = "wildly.wildsonic.config_app." + APP_VERSION
                windll.shell32.SetCurrentProcessExplicitAppUserModelID(myappid)
            except ImportError:
                pass
        else:
            icon_path = None

        if icon_path is not None:
            self.master.iconbitmap(icon_path)

        self.config_params = [
            # Display name, hover text, same row, INI field name, menu type, max per row, Is number, Is Integer, values, default value
            ("System Time Offset", "System Time Offset in seconds.\nClock on recorder will be set to\ncurrent time plus this value.", False, "system_time_offset", "text-box", 1, True, True, (0,100000), 60),
            ("Sampling Rate", "In Hz", False, "sampling_frequency", "drop-down", 3, True, True, [16000, 22050, 24000, 32000, 44100, 48000, 96000], 48000),
            ("Lower Freq", "Lower Cutoff Filter\nFrequency in Hz", False, LOWER_CUTOFF_FREQ_INI_FIELD, "text-box", 3, True, True, (0, None), 0),
            ("Upper Freq", "Upper Cutoff Filter\nFrequency in Hz", False, UPPER_CUTOFF_FREQ_INI_FIELD, "text-box", 3, True, True, (0, None), 100000),
            ("Number of Channels\n", None, False, "number_of_channels", "drop-down", 3, True, True, [1, 2], 1),
            ("Bits per Sample\n", None, False, "bits_per_sample", "drop-down", 3, True, True, [16, 32], 16),
            ("Mic Gain", "Microphone Gain\nin dB", False, "mic_gain", "slider", 3, True, False, (-24, 24), 0),
            ("Time Per audio file", "Audio duration in seconds of each audio file", False, "record_length", "text-box", 3, True, True, (0, 86400), 3600),
            ("Sleep time", "Idle non-recording time in seconds\nbetween each audio file recording.\nSet to 0 for continuous recording.", False, "sleep_interval", "text-box", 3, True, True, (0, 86400), 0),
            ("Folder Structure", "Indicates how the audio files\nshould be organized on the SD card.\nflat - top directory\ndaily - one folder for each day\nhourly - one folder for each hour", False, "folder_structure", "drop-down", 3, False, False, ["flat", "daily", "hourly"], "daily"),
            ("Date Range", "Leave unset if everyday recording", True, DATE_RANGE_INI_FIELD, "date-range-text-box", 1, False, False, None, None),
            ("Time Range", "Leave unset if all-day recording", True, TIME_OF_DAY_INI_FIELD, "time-range-text-box", 1, False, False, None, None),
            ("Days of Week", "All days should be checked if\nrecording every day of the week", True, "days_of_week", "day-of-week-checkboxes", 1, False, False, ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"], [1, 1, 1, 1, 1, 1, 1]),
            ("Transmission\nMode", "Only applicable for devices with connectivity.", False, "transmission_mode", "drop-down", 2, False, False, ["2G", "3G", "4G"], "4G"),
            ("SMS Status Frequency", "Indicates how often in seconds\nthe device should report status to server.\nOnly applicable for devices with connectivity.", False, "sms_frequency", "slider", 2, True, True, (300, 86400), 3600),
        ]

        self.create_widgets()

    def show_tooltip(self, event, hover_text):

        self.tooltip_text = hover_text

        # Create a tooltip window as an instance variable
        self.tooltip_window = tk.Toplevel(self.master)
        self.tooltip_window.wm_overrideredirect(True)  # Remove window decorations
        self.tooltip_window.wm_geometry(f"+{event.x_root + 10}+{event.y_root + 10}")  # Position the window near the cursor

        # Create a label to display the tooltip text
        self.tooltip_label = tk.Label(self.tooltip_window, text=hover_text, background="#ffffe0", relief=tk.SOLID, borderwidth=1, padx=5, pady=2)
        self.tooltip_label.pack()

        # Bind the tooltip window to the leave event of the label
        self.tooltip_label.bind("<Leave>", lambda event: self.tooltip_window.destroy())

        # Set the focus to the tooltip window
        self.tooltip_window.focus_set()

    def hide_tooltip(self, event):

        self.tooltip_text = None

        if self.tooltip_window is not None:
            self.tooltip_window.destroy()
            self.tooltip_window = None
            self.tooltip_label = None

    def show_about_popup(self):
        about_text = "Wildly Tech Pvt. Ltd.\n"
        about_text += "WildSonic Config Generator App.\n"
        about_text += "Version " + APP_VERSION + "\n\n"
        about_text += "This app generates a configuration file for the WildSonic Audio Recorder.\n\n"
        about_text += "The configuration file is saved as 'config.ini' in the selected directory.\n\n"
        about_text += "The configuration file is used to set the parameters of the WildSonic Audio Recorder.\n\n"
        about_text += "In-app icons from icons8.com\n\n"
        messagebox.showinfo("About", about_text)

    def create_widgets(self):

        MAX_ROW_LIMIT = 100000

        row_counter = 0
        row_limit = MAX_ROW_LIMIT
        # Create a scrollable frame
        scrollable_frame = self.master

        # Create a canvas inside the scrollable frame
        canvas = tk.Canvas(scrollable_frame)
        canvas.pack(side="left", fill=tk.BOTH, expand=True)

        # Add a scrollbar to the canvas
        scrollbar = tk.Scrollbar(scrollable_frame, orient=tk.VERTICAL, command=canvas.yview)
        scrollbar.pack(side=tk.RIGHT, fill=tk.Y)

        # Configure the canvas to use the scrollbar
        canvas.configure(yscrollcommand=scrollbar.set)

        # Create a frame inside the canvas to hold the rows
        main_frame = tk.Frame(canvas)
        main_frame.bind("<MouseWheel>", lambda event: canvas.yview_scroll(int(-1*(event.delta/120)), "units"))

        # Add the row frame to the canvas
        canvas.create_window((0, 0), window=main_frame, anchor=tk.NW)

        # Configure the canvas to update scroll region when the frame size changes
        main_frame.bind("<Configure>", lambda event: canvas.configure(scrollregion=canvas.bbox("all")))

        for param_name, hover_text, same_row, ini_field, menu_type, max_row_count, _, _, values, default in self.config_params:

            row_limit = min(row_limit, max_row_count)

            newrow = False
            position_args = {}
            if row_limit == 1:
                row_counter = 0
                row_limit = MAX_ROW_LIMIT
                row_frame = tk.Frame(main_frame)  # Create a new frame inside main_frame
                row_frame.pack(pady=2)  # Pack the new frame into main_frame
            elif row_counter >= row_limit:
                row_counter = 1
                row_frame = tk.Frame(main_frame)  # Create a new frame inside main_frame
                row_frame.pack(pady=2)  # Pack the new frame into main_frame
                row_limit = MAX_ROW_LIMIT
            else:
                if row_counter == 0:
                    row_frame = tk.Frame(main_frame)  # Create a new frame inside main_frame
                    row_frame.pack(pady=2)
                position_args = {"side":tk.LEFT}
                row_counter += 1
                if row_counter == row_limit:
                    row_counter = 0
                    row_limit = MAX_ROW_LIMIT

            item_frame = tk.Frame(row_frame)
            item_frame.pack(padx=5, pady=2, **position_args)

            # if question icon is needed, then create a frame to hold the question icon and the label
            label_frame = tk.Frame(item_frame)
            label = tk.Label(label_frame, text=param_name)
            label.pack(side=tk.LEFT)

            if same_row:
                label_frame.pack(side=tk.LEFT, padx=5)
            else:
                label_frame.pack(pady=2)

            if hover_text is not None:
                script_dir = os.path.dirname(__file__)
                icon_path = os.path.join(script_dir, r"icons8-help-32.png")

                question_icon = tk.PhotoImage(file=icon_path).subsample(2)
                question_button = tk.Button(label_frame, image=question_icon, bd=0, relief=tk.FLAT, cursor="question_arrow")
                question_button.image = question_icon
                question_button.pack(side=tk.LEFT)
                question_button.bind("<Enter>", lambda event, text=hover_text: self.show_tooltip(event, text))
                question_button.bind("<Leave>", lambda event: self.hide_tooltip(event))

            if same_row:
                # Add colon to separate label and menu
                colon_label = tk.Label(label_frame, text=":")
                colon_label.pack(side=tk.LEFT)

            if menu_type == "drop-down":
                menu = ttk.Combobox(item_frame, values=values, state="readonly", width=8)
                menu.pack(pady=2)
                if default is not None:
                    menu.set(default)
            elif menu_type == "slider":
                menu = tk.Scale(item_frame, from_=values[0], to=values[1], orient=tk.HORIZONTAL)
                menu.pack(pady=2)
                if default is not None:
                    menu.set(default)
            elif menu_type == "text-box":
                menu = tk.Entry(item_frame, width=8)
                menu.pack(pady=2)
                if default is not None:
                    menu.insert(0, str(default))  # Set default value
            elif menu_type == "date-range-text-box":
                # 6 dropdowns for date range (2 for year, 2 for month, 2 for day)
                frame = tk.Frame(item_frame)
                frame.pack(pady=2)
                dropdowns = []

                # Add year dropdown (values go from 2000-2099)
                # Add month dropdown (values go from 01-12)
                # Add day dropdown (values go from 01-31)
                year_values = [str(year) for year in range(2000, 2100)]
                year_values.insert(0, "YYYY")  # Allow empty value
                month_values = [f"{month:02d}" for month in range(1, 13)]
                month_values.insert(0, "MM")  # Allow empty value
                day_values = [f"{day:02d}" for day in range(1, 32)]
                day_values.insert(0, "DD")  # Allow empty value

                for i in range(2):
                    dropdown = ttk.Combobox(frame, values=year_values, state="readonly", width=6)
                    dropdown.set("YYYY")
                    dropdown.pack(side=tk.LEFT)
                    dropdowns.append(dropdown)

                    label = tk.Label(frame, text="/")
                    label.pack(side=tk.LEFT)

                    dropdown = ttk.Combobox(frame, values=month_values, state="readonly", width=4)
                    dropdown.set("MM")
                    dropdown.pack(side=tk.LEFT)
                    dropdowns.append(dropdown)

                    label = tk.Label(frame, text="/")
                    label.pack(side=tk.LEFT)

                    dropdown = ttk.Combobox(frame, values=day_values, state="readonly", width=4)
                    dropdown.set("DD")
                    dropdown.pack(side=tk.LEFT)
                    dropdowns.append(dropdown)

                    if i == 0:
                        label = tk.Label(frame, text="-")
                        label.pack(side=tk.LEFT)

                menu = dropdowns
                if default is not None:
                    menu.set(default)
            elif menu_type == "time-range-text-box":
                # Of the form: "HH:MM:SS-HH:MM:SS"
                # 6 dropdowns for time range (2 for hour, 2 for minute, 2 for second)

                frame = tk.Frame(item_frame)
                frame.pack(pady=2)
                dropdowns = []

                hour_values = [f"{hour:02d}" for hour in range(0, 24)]
                hour_values.insert(0, "HH")  # Allow empty value
                minute_values = [f"{minute:02d}" for minute in range(0, 60)]
                minute_values.insert(0, "MM")  # Allow empty value
                second_values = [f"{second:02d}" for second in range(0, 60)]
                second_values.insert(0, "SS")  # Allow empty value

                for i in range(2):
                    dropdown = ttk.Combobox(frame, values=hour_values, state="readonly", width=4)
                    dropdown.set("HH")
                    dropdown.pack(side=tk.LEFT)
                    dropdowns.append(dropdown)

                    label = tk.Label(frame, text=":")
                    label.pack(side=tk.LEFT)

                    dropdown = ttk.Combobox(frame, values=minute_values, state="readonly", width=4)
                    dropdown.set("MM")
                    dropdown.pack(side=tk.LEFT)
                    dropdowns.append(dropdown)

                    label = tk.Label(frame, text=":")
                    label.pack(side=tk.LEFT)

                    dropdown = ttk.Combobox(frame, values=second_values, state="readonly", width=4)
                    dropdown.set("SS")
                    dropdown.pack(side=tk.LEFT)
                    dropdowns.append(dropdown)

                    if i == 0:
                        label = tk.Label(frame, text="-")
                        label.pack(side=tk.LEFT)

                menu = dropdowns
                if default is not None:
                    menu.set(default)
            elif menu_type == "day-of-week-checkboxes":
                # Of the form: "Mon,Tue,Wed,Thu,Fri,Sat,Sun"
                frame = tk.Frame(item_frame)
                frame.pack(pady=2)
                checkboxes = [tk.IntVar() for _ in range(7)]

                checkbox_row_1 = tk.Frame(frame)
                checkbox_row_1.pack()
                for i, day in enumerate(["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"]):
                    checkbox = tk.Checkbutton(checkbox_row_1, text=day, variable=checkboxes[i])
                    checkbox.pack(side=tk.LEFT)

                menu = checkboxes
                if default is not None:
                    for i, day in enumerate(default):
                        checkboxes[i].set(int(day))
            elif menu_type == "checkboxes":
                frame = tk.Frame(item_frame)
                frame.pack(pady=2)
                checkboxes = [tk.IntVar() for _ in values]
                for i, value in enumerate(values):
                    checkbox = tk.Checkbutton(frame, text=value, variable=checkboxes[i])
                    checkbox.pack(side=tk.LEFT)
                menu = checkboxes
                menu.set(default)

            setattr(self, ini_field, menu)

        last_row = tk.Frame(main_frame)
        save_button = tk.Button(last_row, text="Save Config", command=self.save_config)
        save_button.pack(side=tk.TOP, pady=2)

        about_button = tk.Button(last_row,
                                 text="About",
                                 command=self.show_about_popup,
                                 relief=tk.FLAT,
                                 fg="blue",
                                 font=("Arial", 8, "underline"))
        about_button.pack(side=tk.TOP)

        last_row.pack(side=tk.BOTTOM)

    def save_config(self):
        config_values = {}

        system_time_offset = 0

        for param_name, hover_text, _, ini_field, menu_type, _, is_number, is_integer, values, default in self.config_params:

            if menu_type == "date-range-text-box":
                value = [dropdown.get() for dropdown in getattr(self, ini_field)]

                # Validate date format
                add_comment = False

                # First and Fourth dropdowns are years
                for index, year in enumerate(value[::3]):
                    if not re.match(r"\d{4}", year):
                        value[index*3] = "9999"
                        value[index*3+1] = "99"
                        value[index*3+2] = "99"
                        add_comment = True

                # Second and Fifth dropdowns are months
                for index, month in enumerate(value[1::3]):
                    if not re.match(r"\d{2}", month):
                        value[index*3] = "9999"
                        value[index*3+1] = "99"
                        value[index*3+2] = "99"
                        add_comment = True

                # Third and Sixth dropdowns are days
                for index, day in enumerate(value[2::3]):
                    if not re.match(r"\d{2}", day):
                        value[index*3] = "9999"
                        value[index*3+1] = "99"
                        value[index*3+2] = "99"
                        add_comment = True

                value = "-".join(["/".join(value[i:i+3]) for i in range(0, len(value), 3)])
                if add_comment:
                    value += " # 9999/99/99 value indicates no date selected"

            elif menu_type == "time-range-text-box":
                value = [dropdown.get() for dropdown in getattr(self, ini_field)]

                # Validate time format
                for index, hour in enumerate(value[::3]):
                    if not re.match(r"\d{2}", hour):
                        if index == 0:
                            value[index*3] = "00"
                            value[index*3+1] = "00"
                            value[index*3+2] = "00"
                        else:
                            value[index*3] = "24"
                            value[index*3+1] = "00"
                            value[index*3+2] = "00"

                for index, minute in enumerate(value[1::3]):
                    if not re.match(r"\d{2}", minute):
                        if index == 0:
                            value[index*3] = "00"
                            value[index*3+1] = "00"
                            value[index*3+2] = "00"
                        else:
                            value[index*3] = "24"
                            value[index*3+1] = "00"
                            value[index*3+2] = "00"

                for index, second in enumerate(value[2::3]):
                    if not re.match(r"\d{2}", second):
                        if index == 0:
                            value[index*3] = "00"
                            value[index*3+1] = "00"
                            value[index*3+2] = "00"
                        else:
                            value[index*3] = "24"
                            value[index*3+1] = "00"
                            value[index*3+2] = "00"

                value = "-".join([":".join(value[i:i+3]) for i in range(0, len(value), 3)])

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

        # Adjust the lower and upper cutoff frequency text box values
        getattr(self, LOWER_CUTOFF_FREQ_INI_FIELD).delete(0, tk.END)
        getattr(self, LOWER_CUTOFF_FREQ_INI_FIELD).insert(0, str(config_values[LOWER_CUTOFF_FREQ_INI_FIELD]))

        getattr(self, UPPER_CUTOFF_FREQ_INI_FIELD).delete(0, tk.END)
        getattr(self, UPPER_CUTOFF_FREQ_INI_FIELD).insert(0, str(config_values[UPPER_CUTOFF_FREQ_INI_FIELD]))

        if config_values[DATE_RANGE_INI_FIELD].startswith("9999"):
            getattr(self, DATE_RANGE_INI_FIELD)[0].set("YYYY")
            getattr(self, DATE_RANGE_INI_FIELD)[1].set("MM")
            getattr(self, DATE_RANGE_INI_FIELD)[2].set("DD")

        if config_values[DATE_RANGE_INI_FIELD][11:].startswith("9999"):
            getattr(self, DATE_RANGE_INI_FIELD)[3].set("YYYY")
            getattr(self, DATE_RANGE_INI_FIELD)[4].set("MM")
            getattr(self, DATE_RANGE_INI_FIELD)[5].set("DD")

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
    root.geometry("540x525")
    app = ConfigGeneratorApp(root)
    root.mainloop()
