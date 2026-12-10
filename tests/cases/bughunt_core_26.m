% C26: reshaping a deleted handle does not resurrect it.
addpath(fullfile(fileparts(mfilename('fullpath')), 'bughunt_core'));
h = H26(7);
delete(h);
assert(~isvalid(h))
h2 = reshape(h, 1, 1);
assert(~isvalid(h2))
h3 = H26(3);
assert(isvalid(h3))
disp('ok bughunt_core_26')
