import { useState } from 'react';
import { api } from './api.js';
import { BinBuddy } from './BinBuddy.jsx';

const MESSAGE = { wrong: 'Sai mật khẩu', wait: 'Thử lại sau ít phút', down: 'Mất kết nối máy chủ' };

// Shown only when the backend has DASHBOARD_PASSWORD set.
export function Login({ onDone }) {
  const [password, setPassword] = useState('');
  const [state, setState] = useState('idle'); // idle | busy | wrong | wait | down

  async function submit(event) {
    event.preventDefault();
    setState('busy');
    try {
      await api.login(password);
      onDone();
    } catch (error) {
      setState(error.status === 401 ? 'wrong' : error.status === 429 ? 'wait' : 'down');
      setPassword('');
    }
  }

  const upset = state === 'wrong' || state === 'wait' || state === 'down';
  return (
    <form className="card login" onSubmit={submit}>
      <BinBuddy kind="organic" level={upset ? 80 : 35} mood={upset ? 'worried' : 'happy'} />
      <label className="hidden" htmlFor="password">
        Mật khẩu
      </label>
      <input
        id="password"
        type="password"
        autoComplete="current-password"
        placeholder="Mật khẩu"
        value={password}
        onChange={(change) => setPassword(change.target.value)}
        autoFocus
      />
      <button type="submit" className="go" disabled={state === 'busy' || password === ''}>
        Vào
      </button>
      {MESSAGE[state] && (
        <p className="login-note" role="alert">
          {MESSAGE[state]}
        </p>
      )}
    </form>
  );
}
