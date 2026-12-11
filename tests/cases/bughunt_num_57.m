S = sparse([1 2 3; 4 5 6; 7 8 9]);
A = full(S([3 1]));
assert(isequal(A, [7 1]));
B = full(S([3 1], :));
assert(isequal(B, [7 8 9; 1 2 3]));
C = full(S([3 1]) + S([3 1]));
assert(isequal(C, [14 2]));
disp('ok bughunt_num_57');
