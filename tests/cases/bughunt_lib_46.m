% lu with one output returns the packed L\U (Octave)
A = [2 1; 1 3];
[L, U] = lu(A);
assert(isequal(lu(A), [2 1; 0.5 2.5]));
assert(isequal(size(lu(A)), [2 2]));
assert(lu(A)(1, 1) == 2 && lu(A)(2, 1) == 0.5);
disp('ok bughunt_lib_46')
