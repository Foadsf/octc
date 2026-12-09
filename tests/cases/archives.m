% archives: unzip of an embedded zip, gzip/gunzip and tar/untar round trips (self-created data)
base = tempname();
mkdir(base);
zb = uint8([80,75,3,4,20,0,0,0,8,0,7,140,137,93,168,128,138,167,15,0,0,0,200,0,0,0,7,0,0,0,116,111,112,46,116,120,116,203,72,205,201,201,87,168,202,44,224,202,24,210,44,0,80,75,3,4,20,0,0,0,8,0,7,140,137,93,147,99,15,22,13,0,0,0,11,0,0,0,13,0,0,0,115,117,98,47,105,110,110,101,114,46,116,120,116,203,204,203,75,45,82,72,203,204,73,229,2,0,80,75,3,4,20,0,0,0,8,0,7,140,137,93,180,193,159,219,14,0,0,0,12,0,0,0,17,0,0,0,115,117,98,47,100,101,101,112,47,100,97,116,97,46,99,115,118,51,212,49,210,49,230,50,209,49,213,49,227,2,0,80,75,1,2,20,0,20,0,0,0,8,0,7,140,137,93,168,128,138,167,15,0,0,0,200,0,0,0,7,0,0,0,0,0,0,0,0,0,0,0,128,1,0,0,0,0,116,111,112,46,116,120,116,80,75,1,2,20,0,20,0,0,0,8,0,7,140,137,93,147,99,15,22,13,0,0,0,11,0,0,0,13,0,0,0,0,0,0,0,0,0,0,0,128,1,52,0,0,0,115,117,98,47,105,110,110,101,114,46,116,120,116,80,75,1,2,20,0,20,0,0,0,8,0,7,140,137,93,180,193,159,219,14,0,0,0,12,0,0,0,17,0,0,0,0,0,0,0,0,0,0,0,128,1,108,0,0,0,115,117,98,47,100,101,101,112,47,100,97,116,97,46,99,115,118,80,75,5,6,0,0,0,0,3,0,3,0,175,0,0,0,169,0,0,0,0,0]);
zf = fullfile(base, 'in.zip');
fid = fopen(zf, 'wb'); fwrite(fid, zb, 'uint8'); fclose(fid);
out = fullfile(base, 'out');
mkdir(out);
files = unzip(zf, out);
printf('%d entries\n', numel(files));
rel = cellfun(@(f) strrep(strrep(f, out, ''), '\', '/'), files, 'UniformOutput', false);
rel = sort(rel);
printf('%s\n', rel{:});
printf('%s', fileread(fullfile(out, 'sub', 'inner.txt')));
printf('%d\n', numel(fileread(fullfile(out, 'top.txt'))));
x = dlmread(fullfile(out, 'sub', 'deep', 'data.csv'));
disp(x)
% second extraction creates nothing new (existing files are kept)
files2 = unzip(zf, out);
printf('%d\n', numel(files2));
% gzip round trip
src = fullfile(base, 'g.txt');
fid = fopen(src, 'w'); fprintf(fid, '%s\n', repmat('abcdefghij', 1, 50)); fclose(fid);
n = gzip(src);
printf('%d\n', numel(n));
printf('%d\n', exist([src '.gz'], 'file'));
delete(src);
r = gunzip([src '.gz']);
printf('%d\n', numel(r));
txt = fileread(src);
printf('%d %s\n', numel(txt), txt(1:10));
confirm_recursive_rmdir(false);
rmdir(base, 's');
printf('%d\n', exist(base, 'dir'));
