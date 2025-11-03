"use client";
import React from "react";
import type { PopconfirmProps } from "antd";
import { Button, message, Popconfirm } from "antd";

const defaultConfirm: PopconfirmProps["onConfirm"] = (e) => {
  console.log(e);
  message.success("Click on Yes");
};

const defaultCancel: PopconfirmProps["onCancel"] = (e) => {
  console.log(e);
  message.error("Click on No");
};

type DeleteConfirmComponentProps = {
  confirm?: PopconfirmProps["onConfirm"] | null;
  cancel?: PopconfirmProps["onCancel"] | null;
};

const DeleteConfirmComponent: React.FC<DeleteConfirmComponentProps> = ({
  confirm,
  cancel,
}) => (
  <Popconfirm
    title="删除确认"
    description="确定要删除吗?"
    onConfirm={confirm ? confirm : defaultConfirm}
    onCancel={cancel ? cancel : defaultCancel}
    okText="是"
    cancelText="否"
  >
    <Button danger>删除</Button>
  </Popconfirm>
);

export default DeleteConfirmComponent;
