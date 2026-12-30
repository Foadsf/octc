function [y, sz] = __merge_dims__ (x, vd)
  % Y has the elements of X along the dimensions VD in its columns. A reduction of X along VD is the
  % reduction of the columns of Y, reshaped to SZ. An empty VD stands for the first non-singleton dimension.
  sx = size (x);
  if (isempty (vd))
    vd = find (sx != 1, 1);
    if (isempty (vd))
      vd = 1;
    end
  end
  nd = max ([numel(sx), vd]);
  sx(end+1:nd) = 1;
  sz = sx;
  sz(vd) = 1;
  if (isequal (vd, 1))
    y = reshape (x, sx(1), prod (sx(2:end)));
  else
    rest = 1:nd;
    rest(vd) = [];
    y = reshape (permute (x, [vd, rest]), prod (sx(vd)), prod (sx(rest)));
  end
end
