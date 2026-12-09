function s = cell2fields (c, fields, dim, s)
  % (Forge struct) struct array whose fields FIELDS take the slices of C along DIM
  if (nargin < 3)
    print_usage ();
  end
  if (nargin < 4)
    s = struct ();
  end
  if (ischar (fields))
    fields = {fields};
  end
  nf = numel (fields);
  if (size (c, dim) != nf)
    error ("cell2fields: number of fields must equal the size of C along DIM");
  end
  sz = size (c);
  sz(end+1:dim) = 1;
  sz(dim) = 1;
  if (isempty (s) || (isstruct (s) && numel (s) == 1 && numfields (s) == 0))
    s = repmat (struct (), sz);
  elseif (! isequal (size (s), sz))
    error ("cell2fields: structure array must have matching dimensions or be empty");
  end
  perm = [dim, setdiff(1:numel (sz), dim)];
  cc = reshape (permute (c, perm), nf, []);
  for k = 1:nf
    v = cc(k, :);
    [s.(fields{k})] = v{:};
  end
end
