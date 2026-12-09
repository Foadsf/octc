% tar/untar round trip (self-created data). The expected output is hand-verified: GNU Octave on Windows shells out to tar with quoting that fails there.
base = tempname();
mkdir(base);
d2 = fullfile(base, 'tdir');
mkdir(d2);
fid = fopen(fullfile(d2, 'a.txt'), 'w'); fputs(fid, 'alpha'); fclose(fid);
fid = fopen(fullfile(d2, 'b.txt'), 'w'); fputs(fid, 'beta'); fclose(fid);
tf = fullfile(base, 'x.tar');
tar(tf, 'tdir', base);
printf('%d\n', exist(tf, 'file'));
d3 = fullfile(base, 'untarred');
mkdir(d3);
names = untar(tf, d3);
printf('%d\n', numel(names));
printf('%s\n', fileread(fullfile(d3, 'tdir', 'a.txt')));
printf('%s\n', fileread(fullfile(d3, 'tdir', 'b.txt')));
confirm_recursive_rmdir(false);
rmdir(base, 's');
printf('%d\n', exist(base, 'dir'));