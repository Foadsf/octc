% C26: reshaping a deleted handle does not resurrect it. isvalid is
% an octc/MATLAB extension (not implemented in GNU Octave), so the
% checks run only where isvalid exists.
addpath(fullfile(fileparts(mfilename('fullpath')), 'bughunt_core'));
if exist('isvalid') ~= 0
  h = H26(7);
  delete(h);
  assert(~isvalid(h))
  h2 = reshape(h, 1, 1);
  assert(~isvalid(h2))
  h3 = H26(3);
  assert(isvalid(h3))
end
disp('ok bughunt_core_26')
