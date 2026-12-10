% C10: fdisp() writes to the file, not to stdout.
fn = tempname();
fid = fopen(fn, "w");
fdisp(fid, 42);
fdisp(fid, [1 2; 3 4]);
fclose(fid);
txt = fileread(fn);
unlink(fn);
assert(strcmp(txt, sprintf("42\n   1   2\n   3   4\n")))
disp('ok bughunt_core_10')
