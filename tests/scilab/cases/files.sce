mode(0)
f = fullfile(TMPDIR, "octc_scilab_test.txt");
mputl(["first line"; "second line"; "3 4 5"], f);
t = mgetl(f)
fd = mopen(f, "rt");
mgetl(fd, 1)
mgetl(fd)
meof(fd) <> 0
mclose(fd);
fd = mopen(f, "wt");
mfprintf(fd, "%d;%s\n", 1, "a");
mfprintf(fd, "%d;%s\n", [2; 3], ["b"; "c"]);
mclose(fd);
mgetl(f)
isfile(f)
mdelete(f);
isfile(f)
M = [1 2.5; -3 4];
g = fullfile(TMPDIR, "octc_scilab_test.csv");
csvWrite(M, g);
csvRead(g)
mdelete(g);
[p, n, e] = fileparts("dir/name.txt");
n, e
