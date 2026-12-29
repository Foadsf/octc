% File choosers under X11: the "zenity" found first on PATH is a stand-in (see run_file_dialog.sh)
% that records its arguments and answers with fixed names. Prints "PASS: gui_file_dialog".
figure ("Position", [100 100 200 150]); drawnow ();
filt = {"*.csv;*.dat", "Tables"; "*.txt", "Plain text"};
[f, p, k] = uigetfile (filt, "Pick", pwd (), "MultiSelect", "on");
assert (f, {"one.csv", "two words.dat"}); assert (p, "/data/set/"); assert (k, 1);
[f, p] = uigetfile (filt, "Pick", "MultiSelect", "on");
assert (iscell (f) && numel (f) == 2);
f = uigetfile (filt, "Pick");
assert (f, "one.csv");
[f, p] = uiputfile ("*.csv", "Save", "out.csv");
assert ([p f], "/data/set/one.csv");
setenv ("ZENITY_CANCEL", "1");
[f, p, k] = uigetfile (filt, "Pick", "MultiSelect", "on");
assert (isequal (f, 0) && isequal (p, 0) && k == 0);
args = fileread (getenv ("ZENITY_LOG"));
assert (! isempty (strfind (args, "--file-filter=Tables | *.csv *.dat")));
assert (! isempty (strfind (args, "--file-filter=Plain text | *.txt")));
assert (numel (strfind (args, "--multiple")) == 3);
disp ("PASS: gui_file_dialog");
close all
