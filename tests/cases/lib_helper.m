function [total, label] = lib_helper(v, prefix)
  % LIB_HELPER  function file found on the search path (same directory)
  if nargin < 2
    prefix = 'sum';
  end
  total = local_sum(v);
  label = sprintf('%s=%g', prefix, total);
end

function s = local_sum(v)
  % subfunction: private to this file
  s = 0;
  for k = 1:numel(v)
    s = s + v(k);
  end
end
