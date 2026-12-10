% C40: mode counts NaN; N-D frequency output uses the right stride
assert(isnan(mode([NaN NaN 1])));
A = cat(3, [1 1; 1 1], [1 2; 1 1], [2 2; 1 1]);
[m, f] = mode(A, 3);
assert(isequal(m, [1 2; 1 1]));
assert(isequal(f, [2 2; 3 3]));
disp('ok bughunt_lib_40')
