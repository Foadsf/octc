% inputParser - parse function arguments (Octave-compatible, written for octc).
% SPDX-License-Identifier: MIT
%
%   p = inputParser;
%   p.FunctionName = 'fn';
%   p.addRequired('a', @isnumeric);
%   p.addOptional('b', 5, @isnumeric);
%   p.addParameter('mode', 'fast', @ischar);
%   p.addSwitch('verbose');
%   p.parse(varargin{:});
%   p.Results, p.Unmatched, p.UsingDefaults
classdef inputParser < handle

  properties
    CaseSensitive = false;
    FunctionName = '';
    KeepUnmatched = false;
    PartialMatching = true;
    StructExpand = true;
  end

  properties (SetAccess = protected)
    Parameters = cell();
    Results = struct();
    Unmatched = struct();
    UsingDefaults = cell();
  end

  properties (Access = protected)
    RequiredList = {};
    OptionalList = {};
    ParameterList = {};
    SwitchList = {};
    last_idx = 0;
  end

  methods

    function addRequired(this, name, val)
      if nargin < 2
        error('Invalid call to addRequired');
      end
      if nargin < 3
        val = @(x) true;
      end
      if numel(this.OptionalList) || numel(this.ParameterList) || numel(this.SwitchList)
        error(['inputParser.addRequired: can''t have a Required argument ' ...
               'after Optional, Parameter, or Switch']);
      end
      this.validate_name('Required', name);
      this.RequiredList{end+1} = struct('name', name, 'val', {val});
    end

    function addOptional(this, name, def, val)
      if nargin < 3
        error('Invalid call to addOptional');
      end
      if nargin < 4
        val = @(x) true;
      end
      if numel(this.ParameterList) || numel(this.SwitchList)
        error(['inputParser.Optional: can''t have Optional arguments ' ...
               'after Parameter or Switch']);
      end
      this.validate_name('Optional', name);
      this.OptionalList{end+1} = struct('name', name, 'def', {def}, 'val', {val});
    end

    function addParamValue(this, name, def, val)
      if nargin < 3
        error('Invalid call to addParamValue');
      end
      if nargin < 4
        val = @(x) true;
      end
      this.addParameter(name, def, val);
    end

    function addParameter(this, name, def, varargin)
      if nargin < 3 || nargin > 6
        error('Invalid call to addParameter');
      end
      this.validate_name('Parameter', name);
      n_opt = numel(varargin);
      if n_opt == 0 || n_opt == 2
        val = @(x) true;
      else
        val = varargin{1};
        if ~is_function_handle(val)
          error('inputParser.addParameter: VALIDATOR must be a function handle');
        end
      end
      if n_opt >= 2
        if ~strcmpi(varargin{end-1}, 'PartialMatchPriority')
          error('inputParser.addParameter: unrecognized option');
        end
      end
      this.ParameterList{end+1} = struct('name', name, 'def', {def}, 'val', {val});
    end

    function addSwitch(this, name)
      if nargin ~= 2
        error('Invalid call to addSwitch');
      end
      this.validate_name('Switch', name);
      this.SwitchList{end+1} = struct('name', name, 'def', false);
    end

    function parse(this, varargin)
      this.Results = struct();
      this.Unmatched = struct();
      this.UsingDefaults = cell();
      nReq = numel(this.RequiredList);
      if numel(varargin) < nReq
        if ~isempty(this.FunctionName)
          print_usage(this.FunctionName);
        else
          this.fail('inputParser.parse: not enough input arguments');
        end
      end
      pnargin = numel(varargin);

      for idx = 1:nReq
        req = this.RequiredList{idx};
        this.check_arg(req.name, req.val, varargin{idx});
      end

      vidx = nReq;
      idx = 0;
      nOpt = numel(this.OptionalList);
      while vidx < pnargin && idx < nOpt
        idx = idx + 1;
        opt = this.OptionalList{idx};
        vidx = vidx + 1;
        in = varargin{vidx};
        if (this.is_argname('Parameter', in) && vidx < pnargin) || this.is_argname('Switch', in)
          idx = idx - 1;
          vidx = vidx - 1;
          break;
        end
        valid_option = this.check_arg('', opt.val, in);
        if ~valid_option
          if ischar(in) || (this.StructExpand && isstruct(in) && isscalar(in))
            idx = idx - 1;
            vidx = vidx - 1;
            break;
          else
            this.fail(sprintf(['failed validation of ''%s''\n' ...
                               'Validation function: %s'], opt.name, this.handle_text(opt.val)));
          end
        end
        this.Results.(opt.name) = in;
      end

      while idx < nOpt
        idx = idx + 1;
        opt = this.OptionalList{idx};
        this.UsingDefaults{end+1} = opt.name;
        this.Results.(opt.name) = opt.def;
      end

      while vidx < pnargin
        vidx = vidx + 1;
        name = varargin{vidx};
        if this.StructExpand && isstruct(name) && isscalar(name)
          expanded = [fieldnames(name) struct2cell(name)]';
          expanded = expanded(:)';
          if isempty(expanded)
            continue;
          end
          varargin = [varargin(1:vidx-1), expanded, varargin(vidx+1:end)];
          pnargin = numel(varargin);
          name = varargin{vidx};
        end
        if ~ischar(name)
          this.fail('Parameter or Switch name must be a string');
        end
        if this.is_argname('Parameter', name)
          vidx = vidx + 1;
          if vidx > pnargin
            this.fail(sprintf('no value for parameter ''%s''', name));
          end
          p = this.ParameterList{this.last_idx};
          this.check_arg(p.name, p.val, varargin{vidx});
        elseif this.is_argname('Switch', name)
          s = this.SwitchList{this.last_idx};
          this.Results.(s.name) = true;
        else
          vidx = vidx + 1;
          if vidx <= pnargin && this.KeepUnmatched
            this.Unmatched.(name) = varargin{vidx};
          else
            this.fail(sprintf('argument ''%s'' is not a declared parameter or switch', name));
          end
        end
      end

      this.add_missing('Parameter');
      this.add_missing('Switch');
      this.Results = orderfields(this.Results);
    end

    function disp(this)
      if nargin ~= 1
        error('Invalid call to disp');
      end
      printf('inputParser object with properties:\n\n');
      printf(['   FunctionName    : "%s"\n' ...
              '   CaseSensitive   : %s\n' ...
              '   KeepUnmatched   : %s\n' ...
              '   PartialMatching : %s\n' ...
              '   StructExpand    : %s\n\n'], ...
             this.FunctionName, this.bool_text(this.CaseSensitive), ...
             this.bool_text(this.KeepUnmatched), this.bool_text(this.PartialMatching), ...
             this.bool_text(this.StructExpand));
      printf('Defined parameters:\n\n   {%s}\n', strjoin(this.Parameters, ', '));
    end

  end

  methods (Access = private)

    function s = bool_text(this, x)
      if any(x)
        s = 'true';
      else
        s = 'false';
      end
    end

    function s = handle_text(this, f)
      s = func2str(f);
      if isempty(s) || s(1) ~= '@'
        s = ['@' s];
      end
      s = [s "\n"];
    end

    function validate_name(this, type, name)
      if ~isvarname(name)
        error('inputParser.add%s: NAME is an invalid identifier', type);
      elseif any(strcmpi(this.Parameters, name))
        error('inputParser.add%s: argname ''%s'' has already been declared', type, name);
      end
      this.Parameters{end+1} = name;
      this.Parameters = sort(this.Parameters);
    end

    % run a validator; with name given, errors out when the validation fails
    function ok = check_arg(this, name, val, in)
      ans = true;
      msg = '';
      try
        val(in);
        ok = ans;
      catch err
        ok = false;
        msg = err.message;
      end
      if ~isempty(name)
        if ~ok
          if ~isempty(msg)
            this.fail(msg);
          else
            this.fail(sprintf('failed validation of ''%s''.  Checked with "%s"', name, func2str(val)));
          end
        end
        this.Results.(name) = in;
      end
    end

    function r = is_argname(this, type, name)
      r = ischar(name) && isrow(name);
      this.last_idx = 0;
      if ~r
        return;
      end
      if strcmp(type, 'Parameter')
        list = this.ParameterList;
      else
        list = this.SwitchList;
      end
      n = numel(list);
      fnames = cell(1, n);
      for k = 1:n
        fnames{k} = list{k}.name;
      end
      if n == 0
        r = false;
        return;
      end
      if this.PartialMatching
        if this.CaseSensitive
          idx = strncmp(name, fnames, numel(name));
        else
          idx = strncmpi(name, fnames, numel(name));
        end
        cnt = sum(idx);
        if cnt > 1
          if this.CaseSensitive
            exact = strcmp(name, fnames);
          else
            exact = strcmpi(name, fnames);
          end
          exact = exact & idx;
          if any(exact)
            idx = exact;
            cnt = 1;
          else
            matches = sprintf('''%s'', ', fnames{idx});
            matches = matches(1:end-1);
            matches(end) = '.';
            this.fail(sprintf('argument ''%s'' matches more than one %s: %s', name, type, matches));
          end
        end
        r = cnt > 0;
      else
        if this.CaseSensitive
          idx = strcmp(name, fnames);
        else
          idx = strcmpi(name, fnames);
        end
        r = any(idx(:));
      end
      if r
        this.last_idx = find(idx, 1);
      end
    end

    function add_missing(this, type)
      if strcmp(type, 'Parameter')
        list = this.ParameterList;
      else
        list = this.SwitchList;
      end
      for k = 1:numel(list)
        item = list{k};
        if ~isfield(this.Results, item.name)
          this.Results.(item.name) = item.def;
          this.UsingDefaults{end+1} = item.name;
        end
      end
    end

    function fail(this, msg)
      where = '';
      if ~isempty(this.FunctionName)
        where = [this.FunctionName ': '];
      end
      error('%s%s', where, msg);
    end

  end

end
