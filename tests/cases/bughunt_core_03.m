% C3: isequal() on class objects: value classes compare property-wise,
% handle classes compare by identity.
addpath(fullfile(fileparts(mfilename('fullpath')), 'bughunt_core'));
assert(isequal(V3(5), V3(5)))
assert(~isequal(V3(5), V3(6)))
assert(~isequal(V3(5), 5))
h1 = H26(7);
h2 = h1;
assert(isequal(h1, h2))
h3 = H26(7);
assert(~isequal(h1, h3))
disp('ok bughunt_core_03')
