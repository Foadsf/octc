x = [0 1 0 1]; y = [0 0 1 1];
tri = [1 2 3; 2 4 3];
XI = [0.25 0.75; 0.25 0.75]; YI = [0.25 0.25; 0.75 0.75];
t = tsearch(x, y, tri, XI, YI);
assert(isequal(size(t), [4 1]));
assert(isequal(t, [1; 1; 1; 2]));
disp('ok bughunt_num_69');
