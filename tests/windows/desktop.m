% desktop.m - what a packaged desktop program needs from its executable; see tests/run_windows.py.
% Prints the same lines in GNU Octave when greeting.txt lies next to it.
here = fileparts (mfilename ('fullpath'));

% a data file compiled in with --add-file is read like the file it stands for
f = fullfile (here, 'greeting.txt');
printf ('exist %d\n', exist (f, 'file'));
printf ('text  %s\n', strtrim (fileread (f)));
fid = fopen (fullfile (here, '.', 'greeting.txt'), 'r');
printf ('fgetl %s\n', fgetl (fid));
fclose (fid);
printf ('other %d %d\n', exist (fullfile (here, 'missing.txt'), 'file'), fopen (fullfile (here, 'missing.txt'), 'r'));

% file names outside the system's 8-bit code page
d = fullfile (tempdir (), ['octc_' char([206 169]) '_' char([195 169]) '_' num2str(getpid ())]);
[ok, msg] = mkdir (d);
g = fullfile (d, [char([206 188]) ' ' char([230 184 172]) '.txt']);
fid = fopen (g, 'w');
fprintf (fid, 'inside');
fclose (fid);
l = dir (d);
l = l(! [l.isdir]);
printf ('name  %s\n', mat2str (double (l(1).name)));
printf ('read  %s\n', fileread (g));

% commands
[st, out] = system ('echo one&& echo two');
printf ('shell %d %s\n', st, mat2str (double (out)));
if (ispc ())
  [st, out] = system (['type "' g '"']);
else
  [st, out] = system (['cat "' g '"']);
end
printf ('type  %d %s\n', st, out);
delete (g);
rmdir (d);
printf ('gone  %d\n', exist (d, 'dir'));
