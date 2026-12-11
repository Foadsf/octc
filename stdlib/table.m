classdef table
  % TABLE  Column-oriented heterogeneous tabular array (MATLAB-compatible).
  properties
    Properties
    Data
  end

  methods
    function obj = table (varargin)
      varnames = {};
      rownames = {};
      cols = {};
      k = 1;
      n = nargin;
      while (k <= n)
        if (ischar (varargin{k}) && k < n && ...
            (strcmpi (varargin{k}, 'VariableNames') || strcmpi (varargin{k}, 'RowNames')))
          if (strcmpi (varargin{k}, 'VariableNames'))
            varnames = varargin{k + 1};
          else
            rownames = varargin{k + 1};
          end
          k = k + 2;
        else
          cols{end + 1} = varargin{k};
          nm = inputname (k);
          if (isempty (nm))
            nm = sprintf ('Var%d', numel (cols));
          end
          if (numel (varnames) < numel (cols))
            varnames{numel (cols)} = nm;
          end
          k = k + 1;
        end
      end

      nc = numel (cols);
      nr = 0;
      for j = 1:nc
        c = cols{j};
        if (ischar (c) && size (c, 1) > 1)
          c = cellstr (c);
        elseif (size (c, 1) == 1 && size (c, 2) > 1 && ~ischar (c))
          c = c(:);
        end
        cols{j} = c;
        if (j == 1)
          nr = size (c, 1);
        end
      end
      if (numel (varnames) < nc)
        for j = (numel (varnames) + 1):nc
          varnames{j} = sprintf ('Var%d', j);
        end
      end
      obj.Data = cols;
      obj.Properties = struct ('VariableNames', {varnames(:).'}, 'RowNames', {rownames(:)});
    end

    function varargout = size (obj, dim)
      nc = numel (obj.Data);
      nr = 0;
      if (nc > 0)
        nr = size (obj.Data{1}, 1);
      end
      if (nargin >= 2)
        if (dim == 1)
          varargout = {nr};
        elseif (dim == 2)
          varargout = {nc};
        else
          varargout = {1};
        end
      elseif (nargout <= 1)
        varargout = {[nr, nc]};
      else
        varargout = cell (1, nargout);
        varargout{1} = nr;
        varargout{2} = nc;
        for k = 3:nargout
          varargout{k} = 1;
        end
      end
    end

    function h = height (obj)
      sz = size (obj);
      h = sz(1);
    end

    function w = width (obj)
      w = numel (obj.Data);
    end

    function val = subsref (obj, s)
      t1 = s(1).type;
      if (strcmp (t1, '.'))
        nm = s(1).subs;
        if (strcmp (nm, 'Properties'))
          val = obj.Properties;
        elseif (strcmp (nm, 'Data'))
          val = obj.Data;
        else
          idx = find (strcmp (obj.Properties.VariableNames, nm), 1);
          if (isempty (idx))
            error ('table: unrecognized variable name ''%s''', nm);
          end
          val = obj.Data{idx};
        end
      elseif (strcmp (t1, '{}'))
        subs = s(1).subs;
        [nr, nc] = size (obj);
        if (numel (subs) ~= 2)
          error ('table: brace indexing requires 2 subscripts (rows, cols)');
        end
        ridx = __tbl_resolve_rows (subs{1}, nr, obj.Properties.RowNames);
        cidx = __tbl_resolve_cols (subs{2}, nc, obj.Properties.VariableNames);
        all_num = true;
        for j = 1:numel (cidx)
          col = obj.Data{cidx(j)};
          if (~isnumeric (col) && ~islogical (col))
            all_num = false;
            break;
          end
        end
        if (all_num)
          val = [];
          for j = 1:numel (cidx)
            col = obj.Data{cidx(j)};
            val = [val, double(col(ridx, :))];
          end
        else
          val = cell (numel (ridx), numel (cidx));
          for j = 1:numel (cidx)
            col = obj.Data{cidx(j)};
            for i = 1:numel (ridx)
              if (iscell (col))
                val{i, j} = col{ridx(i)};
              else
                val{i, j} = col(ridx(i));
              end
            end
          end
        end
      elseif (strcmp (t1, '()'))
        subs = s(1).subs;
        [nr, nc] = size (obj);
        if (numel (subs) ~= 2)
          error ('table: paren indexing requires 2 subscripts (rows, cols)');
        end
        ridx = __tbl_resolve_rows (subs{1}, nr, obj.Properties.RowNames);
        cidx = __tbl_resolve_cols (subs{2}, nc, obj.Properties.VariableNames);
        new_cols = cell (1, numel (cidx));
        new_vn = cell (1, numel (cidx));
        for j = 1:numel (cidx)
          col = obj.Data{cidx(j)};
          new_cols{j} = col(ridx, :);
          new_vn{j} = obj.Properties.VariableNames{cidx(j)};
        end
        if (~isempty (obj.Properties.RowNames))
          new_rn = obj.Properties.RowNames(ridx);
          val = table (new_cols{:}, 'VariableNames', new_vn, 'RowNames', new_rn);
        else
          val = table (new_cols{:}, 'VariableNames', new_vn);
        end
      else
        error ('table: unsupported indexing type %s', t1);
      end
      if (numel (s) > 1)
        val = subsref (val, s(2:end));
      end
    end

    function disp (obj)
      [nr, nc] = size (obj);
      vn = obj.Properties.VariableNames;
      rn = obj.Properties.RowNames;
      has_rn = ~isempty (rn);
      if (has_rn)
        fprintf ('%-20s', '');
      end
      for c = 1:nc
        fprintf ('  %-14s', vn{c});
      end
      fprintf ('\n');
      for r = 1:nr
        if (has_rn)
          fprintf ('%-20s', rn{r});
        end
        for c = 1:nc
          col = obj.Data{c};
          if (iscell (col))
            v = col{r};
            if (ischar (v))
              fprintf ('  %-14s', v);
            else
              fprintf ('  %-14g', double (v));
            end
          else
            fprintf ('  %-14g', double (col(r)));
          end
        end
        fprintf ('\n');
      end
    end
  end
end

function ridx = __tbl_resolve_rows (sub, nr, rownames)
  if (ischar (sub) && strcmp (sub, ':'))
    ridx = 1:nr;
  elseif (islogical (sub))
    ridx = find (sub);
  elseif (isnumeric (sub))
    ridx = sub(:).';
  elseif (ischar (sub))
    ridx = find (strcmp (rownames, sub));
  elseif (iscell (sub))
    ridx = [];
    for k = 1:numel (sub)
      hit = find (strcmp (rownames, sub{k}), 1);
      if (~isempty (hit)), ridx(end + 1) = hit; end
    end
  else
    error ('table: invalid row subscript');
  end
end

function cidx = __tbl_resolve_cols (sub, nc, varnames)
  if (ischar (sub) && strcmp (sub, ':'))
    cidx = 1:nc;
  elseif (islogical (sub))
    cidx = find (sub);
  elseif (isnumeric (sub))
    cidx = sub(:).';
  elseif (ischar (sub))
    cidx = find (strcmp (varnames, sub));
  elseif (iscell (sub))
    cidx = [];
    for k = 1:numel (sub)
      hit = find (strcmp (varnames, sub{k}), 1);
      if (~isempty (hit)), cidx(end + 1) = hit; end
    end
  else
    error ('table: invalid column subscript');
  end
end
