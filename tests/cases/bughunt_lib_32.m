% magic(2) golden values (Octave: [4 3; 1 2], unlike MATLAB)
assert(isequal(magic(2), [4 3; 1 2]));
assert(isequal(magic(1), 1));
assert(isequal(magic(3), [8 1 6; 3 5 7; 4 9 2]));
disp('ok bughunt_lib_32')
