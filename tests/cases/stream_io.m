% stream I/O (fseek/ftell/fread/fwrite/fscanf/sscanf), delimited text and save/load round trips (self-created data)
base = tempname();
mkdir(base);
f = fullfile(base, 'bin.dat');
fid = fopen(f, 'w+');
printf('%d\n', fwrite(fid, 1:10, 'uint8'));
printf('%d\n', fwrite(fid, [1.5 2.5], 'double'));
printf('%d\n', fwrite(fid, int16([-2 300]), 'int16'));
printf('%d\n', ftell(fid));
printf('%d\n', fseek(fid, 0, 'bof'));
a = fread(fid, 3, 'uint8')';
printf('%d ', a); printf('\n');
printf('%d\n', ftell(fid));
printf('%d\n', fseek(fid, 2, 'cof'));
b = fread(fid, [1 2], 'uint8=>uint8');
printf('%s %d %d\n', class(b), b);
printf('%d\n', fseek(fid, 10, SEEK_SET));
x = fread(fid, 2, 'double')';
printf('%g %g\n', x);
y = fread(fid, 2, 'int16')';
printf('%d %d\n', y);
printf('%d\n', feof(fid));
z = fread(fid, 1);
printf('%d %d\n', isempty(z), feof(fid));
printf('%d\n', fseek(fid, 100, 'bof'));
printf('%d\n', fseek(fid, -2, 'eof'));
printf('%d\n', fread(fid, 1, 'uint8'));
frewind(fid);
printf('%d\n', ftell(fid));
q = fread(fid, [2 3], 'uint8');
printf('%s\n', mat2str(q));
w = fread(fid, 4, 'uint8', 1)';
printf('%d ', w); printf('\n');
fclose(fid);
% text with fscanf / sscanf
f = fullfile(base, 'num.txt');
fid = fopen(f, 'w'); fprintf(fid, '%d %f\n', [1 2; 3.5 4.5]); fclose(fid);
fid = fopen(f, 'r');
[v, n] = fscanf(fid, '%d %f', [2 Inf]);
fclose(fid);
printf('%s %d\n', mat2str(v), n);
[a, n, msg] = sscanf('10 20 abc', '%d');
printf('%s %d [%s]\n', mat2str(a), n, msg);
printf('%s\n', mat2str(sscanf('3.5,4.5', '%f,%f')));
printf('%s\n', mat2str(sscanf('hello 42', '%s %d')'));
[tok, rest] = strtok('alpha beta');
printf('%s|%s\n', tok, rest);
% delimited text
f = fullfile(base, 'm.csv');
dlmwrite(f, [1 2.5; 3 4], ';');
printf('%s', strrep(fileread(f), char(13), ''));
csvwrite(f, [1 2; 3 4]);
printf('%s', strrep(fileread(f), char(13), ''));
dlmwrite(f, [5 6], '-append');
printf('%s', strrep(fileread(f), char(13), ''));
m = csvread(f);
printf('%s\n', mat2str(m));
% textscan / strread
c = textscan("1,2\n3,4", '%f %f', 'Delimiter', ',');
printf('%s %s\n', mat2str(c{1}), mat2str(c{2}));
c = textscan("a 1\nb 2", '%s %d');
printf('%s %s %s\n', c{1}{:}, class(c{2}));
[p, q] = strread('1 2 3 4', '%f %f');
printf('%s %s\n', mat2str(p), mat2str(q));
% save / load round trips
A = magic(4); s = 'text'; c = {1, 'two'}; st.x = [1 2 3]; st.y = 'why'; l = [true false]; i8 = int8([1 -2 3]);
for fmt = {'-text', '-binary', '-mat', '-v7'}
  f = fullfile(base, 'vars.dat');
  save(fmt{1}, f, 'A', 's', 'c', 'st', 'l', 'i8');
  A = []; s = []; c = []; st = []; l = []; i8 = [];
  load(f);
  printf('%s %d %d %s %s %s %d %s\n', fmt{1}, isequal(A, magic(4)), isequal(s, 'text'), class(c{2}), st.y, mat2str(l), numel(c), class(i8));
end
S = load(f);
printf('%s\n', strjoin(sort(fieldnames(S))', ','));
confirm_recursive_rmdir(false);
rmdir(base, 's');